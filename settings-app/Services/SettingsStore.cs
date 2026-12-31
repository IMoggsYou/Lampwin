// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Windows.Threading;

namespace MacWin.Settings;

/// <summary>
/// settings.json (%APPDATA%\MacWin) &lt;-&gt; SettingsModel. Changes are saved a moment after
/// the last edit (like macOS: no "Apply" button), then MacWin is told to reload them. Keys
/// this app does not know are preserved. Edits made elsewhere (the tray menu) are picked
/// up through a file watcher.
/// </summary>
public sealed class SettingsStore
{
    public static string Folder { get; } =
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "MacWin");
    public static string FilePath { get; } = Path.Combine(Folder, "settings.json");

    private bool _hasFile;
    private readonly DispatcherTimer _saveTimer = new() { Interval = TimeSpan.FromMilliseconds(250) };
    private readonly FileSystemWatcher? _watcher;
    private JsonObject _root = new();
    private bool _loading;
    private JsonObject _baseline = new();
    private bool _dirty;
    private int _retries;
    public event Action? SaveFailed;

    public SettingsModel Model { get; } = new();

    /// <summary>MacWin made a new settings file (a new install): the welcome sheet shows once.</summary>
    public bool WelcomePending { get; private set; }

    // A first-run draft has no file watcher or subscriptions to automatic saves.
    private SettingsStore(JsonObject draft) => LoadDocument(draft);

    public SettingsStore()
    {
        _saveTimer.Tick += (_, _) =>
        {
            _saveTimer.Stop();
            Save();
        };
        Model.Changed += () =>
        {
            if (_loading || App.Snapshot) return;
            _dirty = true;
            _retries = 0;
            _saveTimer.Stop();
            _saveTimer.Start();
        };

        if (App.Snapshot) return;
        Directory.CreateDirectory(Folder);
        try
        {
            _watcher = new FileSystemWatcher(Folder, "settings.json")
            {
                NotifyFilter = NotifyFilters.LastWrite | NotifyFilters.FileName,
                EnableRaisingEvents = true,
            };
            _watcher.Changed += OnFileChanged;
            _watcher.Renamed += OnFileChanged;
            _watcher.Created += OnFileChanged;
        }
        catch (IOException)
        {
            _watcher = null;
        }
    }

    private void OnFileChanged(object sender, FileSystemEventArgs e)
    {
        System.Windows.Application.Current?.Dispatcher.BeginInvoke(() =>
        {
            if (_dirty) return;
            try
            {
                var current = ReadRoot();
                if (!JsonNode.DeepEquals(_root, current)) LoadDocument(current);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
            {
                App.Log(ex.Message);   // Leave the last good model in place.
            }
        });
    }

    public void Load()
    {
        if (!App.Snapshot) LoadDocument(ReadRoot());
        else LoadDocument(new JsonObject { ["noInject"] = new JsonArray() });
    }

    private void LoadDocument(JsonObject current)
    {
        _loading = true;
        Model.SuppressSideEffects = true;
        try
        {
            _root = current;
            WelcomePending = Bool(_root, "welcome", false);
            var m = Model;
            m.Enabled = Bool(_root, "enabled", true);
            m.DevMode = Bool(_root, "devMode", false);
            SettingsModel.Replace(m.DevAllowlist, Strings(_root, "devAllowlist", DefaultDevAllowlist));
            SettingsModel.Replace(m.NoInject, Strings(_root, "noInject", DefaultNoInject));
            m.Language = Str(_root, "language", "auto");
            var updates = _root["updates"] as JsonObject ?? new JsonObject();
            m.UpdateCheck = Bool(updates, "check", true);
            m.UpdateAutoInstall = Bool(updates, "autoInstall", true);
            m.UpdatePrompt = Bool(updates, "prompt", true);
            var genie = _root["genie"] as JsonObject ?? new JsonObject();
            // Classic is the default (the same as the host's settings_store.h).
            int style = System.Array.IndexOf(SettingsModel.StyleNames, Str(genie, "style", "classic"));
            m.Style = style >= 0 ? style : 1;
            m.DurationMs = Num(genie, "durationMs", 450);
            m.Restore = Bool(genie, "restoreAnimation", true);
            m.OpenEffect = Effect(genie, "openAnimation", 1);
            m.CloseEffect = Effect(genie, "closeAnimation", 1);
            m.OpenDurationMs = Num(genie, "openDurationMs", 450);
            m.CloseDurationMs = Num(genie, "closeDurationMs", 400);
            m.MultiMonitor = Bool(genie, "multiMonitor", false);
            m.FollowSystemMotion = Bool(genie, "followSystemMotion", true);
            m.FollowEnergySaver = Bool(genie, "followEnergySaver", true);
            m.UnhideTaskbar = Bool(genie, "unhideTaskbar", true);
            m.UnhideDurationMs = Num(genie, "unhideDurationMs", 450);
            m.MeshQuality = Num(genie, "meshQuality", 48);
            m.CornerRadius = Num(genie, "cornerRadius", 15);
            m.CornerSmoothing = Num(genie, "cornerSmoothing", 100);
            m.WindowBorders = Bool(genie, "windowBorders", true);
            var island = _root["island"] as JsonObject ?? new JsonObject();
            m.IslandEnabled = Bool(island, "enabled", true);
            m.IslandMusic = Bool(island, "music", true);
            m.IslandYouTube = Bool(island, "youtube", false);
            m.IslandCalls = Bool(island, "calls", true);
            m.IslandMirroring = Bool(island, "mirroring", true);
            m.IslandCharging = Bool(island, "charging", true);
            m.IslandLowBattery = Bool(island, "lowBattery", true);
            m.IslandAirplane = Bool(island, "airplane", true);
            m.IslandMobileData = Bool(island, "mobileData", true);
            m.IslandSilent = Bool(island, "silent", true);
            m.IslandOutput = Bool(island, "output", true);
            m.IslandHoverExpand = Bool(island, "hoverExpand", true);
            m.IslandMonitor = Str(island, "monitor", "main") == "active" ? 1 : 0;
            SettingsModel.Replace(m.Excluded, Strings(genie, "excludedPrograms", []));
            var icons = _root["appIcons"] as JsonObject ?? new JsonObject();
            m.AppIcons = Bool(icons, "enabled", true);
            var apps = icons["apps"] as JsonObject ?? new JsonObject();
            var choices = apps.Where(kv => kv.Value is JsonValue v && v.TryGetValue(out string? _))
                .Select(kv => new AppIconChoice(kv.Key.ToLowerInvariant(), (string)kv.Value!)).ToList();
            if (!choices.SequenceEqual(m.AppIconChoices))
            {
                m.AppIconChoices.Clear();
                foreach (var c in choices) m.AppIconChoices.Add(c);
            }
            var widgets = _root["widgets"] as JsonObject ?? new JsonObject();
            m.WidgetsShow = Bool(widgets, "show", true);
            m.WidgetScale = Num(widgets, "scale", 100);
            m.Fahrenheit = Str(widgets, "units", "c") == "f";
            m.ClockSeconds = Bool(widgets, "clockSeconds", true);
            m.AutoPlace = Bool(widgets, "autoPlace", true);
            var place = widgets["place"] as JsonObject ?? new JsonObject();
            double lat = Num(place, "latitude", double.NaN), lon = Num(place, "longitude", double.NaN);
            bool hasPlace = Str(place, "name", "").Length > 0 && Math.Abs(lat) <= 90 && Math.Abs(lon) <= 180;
            m.SetPlace(hasPlace ? Str(place, "name", "") : "", hasPlace ? lat : 0, hasPlace ? lon : 0);
            SyncWidgets(m.Widgets, widgets["items"] as JsonArray);
            var desktop = _root["desktop"] as JsonObject ?? new JsonObject();
            var corners = desktop["hotCorners"] as JsonObject ?? new JsonObject();
            m.Corners = SettingsModel.CornerNames
                .Select(c => Math.Max(0, System.Array.IndexOf(SettingsModel.CornerActionNames, Str(corners, c, "none"))))
                .ToArray();
            m.OverviewHotkey = Bool(desktop, "overviewHotkey", false);
            var appearance = _root["appearance"] as JsonObject ?? new JsonObject();
            m.DarkModeSchedule = Bool(appearance, "darkMode", false);
            m.WallpaperSchedule = Bool(appearance, "wallpaper", false);
            m.DayWallpaper = Str(appearance, "dayWallpaper", "");
            m.NightWallpaper = Str(appearance, "nightWallpaper", "");
            m.FollowSun = Str(appearance, "schedule", "sun") != "times";
            m.DayStart = Str(appearance, "dayStart", "07:00");
            m.NightStart = Str(appearance, "nightStart", "19:00");
            _baseline = BuildDocument();
            _dirty = false;
            _retries = 0;
        }
        finally
        {
            Model.SuppressSideEffects = false;
            _loading = false;
        }
    }

    // Keep the live model and the welcome flag intact until the whole profile is
    // on disk. A failed attempt can be retried with another choice, including Keep.
    internal JsonObject StageWelcome(Action<SettingsModel> apply)
    {
        var draft = new SettingsStore(BuildDocument()) { WelcomePending = false };
        apply(draft.Model);
        return draft.BuildDocument();
    }

    internal bool TryFinishWelcome(Action<SettingsModel> apply)
    {
        if (!Save(immediate: true, staged: StageWelcome(apply))) return false;
        _saveTimer.Stop();
        return true;
    }

    /// <summary>Flush returns false if the current edit is still in memory only.</summary>
    public bool Flush()
    {
        _saveTimer.Stop();
        return !_dirty || Save(immediate: true);
    }

    internal bool TrySaveIcons(IReadOnlyDictionary<string, string> assignments)
    {
        var staged = BuildDocument();
        var apps = new JsonObject();
        foreach (var (program, id) in assignments) apps[program] = id;
        staged["appIcons"]!["apps"] = apps;
        if (!Save(immediate: true, staged: staged, checkIcons: true)) return false;
        _saveTimer.Stop();
        return true;
    }

    private bool Save(bool immediate = false, JsonObject? staged = null, bool checkIcons = false)
    {
        if (App.Snapshot)
        {
            if (staged is not null) LoadDocument(staged);
            return true;
        }
        try
        {
            using var guard = SettingsDocument.Lock(FilePath);
            var disk = ReadRoot();
            if (checkIcons && !JsonNode.DeepEquals(_root["appIcons"], disk["appIcons"]))
                throw new SettingsConflictException("appIcons");
            var edited = staged ?? BuildDocument();
            bool remote = !JsonNode.DeepEquals(_root, disk);
            var result = _hasFile ? SettingsDocument.Merge(_baseline, edited, _root, disk) : edited;
            SettingsDocument.Write(FilePath, result, !_hasFile);
            _hasFile = true;
            _dirty = false;
            _retries = 0;
            if (remote || staged is not null) LoadDocument(result);
            else
            {
                _root = result;
                _baseline = edited;
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            App.Log($"Settings: save failed ({ex.Message})");
            // Only a sharing or lock violation can be resolved by a short retry.
            bool busy = ex is IOException && (ex.HResult & 0xFFFF) is 32 or 33;
            if (!immediate && busy && _retries++ < 3) _saveTimer.Start();
            else if (!immediate) SaveFailed?.Invoke();
            return false;
        }
        HostControl.NotifyReload();
        return true;
    }

    private JsonObject BuildDocument()
    {
        var root = (JsonObject)_root.DeepClone();
        if (!WelcomePending) root.Remove("welcome");
        var m = Model;
        root["enabled"] = m.Enabled;
        root["devMode"] = m.DevMode;
        root["devAllowlist"] = Array(m.DevAllowlist);
        root["noInject"] = Array(m.NoInject);
        root["language"] = m.Language;
        var updates = root["updates"] as JsonObject ?? new JsonObject();
        updates["check"] = m.UpdateCheck;
        updates["autoInstall"] = m.UpdateAutoInstall;
        updates["prompt"] = m.UpdatePrompt;
        root["updates"] = updates;
        var genie = root["genie"] as JsonObject ?? new JsonObject();
        genie["style"] = SettingsModel.StyleNames[m.Style];
        genie["durationMs"] = (int)m.DurationMs;
        genie["restoreAnimation"] = m.Restore;
        genie.Remove("launchAnimation");
        genie["openAnimation"] = SettingsModel.EffectNames[m.OpenEffect];
        genie["closeAnimation"] = SettingsModel.EffectNames[m.CloseEffect];
        genie["openDurationMs"] = (int)m.OpenDurationMs;
        genie["closeDurationMs"] = (int)m.CloseDurationMs;
        genie["multiMonitor"] = m.MultiMonitor;
        genie["followSystemMotion"] = m.FollowSystemMotion;
        genie["followEnergySaver"] = m.FollowEnergySaver;
        genie["unhideTaskbar"] = m.UnhideTaskbar;
        genie["unhideDurationMs"] = (int)m.UnhideDurationMs;
        genie["meshQuality"] = (int)m.MeshQuality;
        genie["cornerRadius"] = (int)m.CornerRadius;
        genie["cornerSmoothing"] = (int)m.CornerSmoothing;
        // Every program's windows always get Windows' smooth corners now: no switches left.
        genie.Remove("windowCorners");
        genie.Remove("smoothCorners");
        genie["windowBorders"] = m.WindowBorders;
        var island = root["island"] as JsonObject ?? new JsonObject();
        island["enabled"] = m.IslandEnabled;
        island["music"] = m.IslandMusic;
        island["youtube"] = m.IslandYouTube;
        island["calls"] = m.IslandCalls;
        island["mirroring"] = m.IslandMirroring;
        island["charging"] = m.IslandCharging;
        island["lowBattery"] = m.IslandLowBattery;
        island["airplane"] = m.IslandAirplane;
        island["mobileData"] = m.IslandMobileData;
        island["silent"] = m.IslandSilent;
        island["output"] = m.IslandOutput;
        island["hoverExpand"] = m.IslandHoverExpand;
        island["monitor"] = m.IslandMonitor == 1 ? "active" : "main";
        root["island"] = island;
        genie["excludedPrograms"] = Array(m.Excluded);
        root["genie"] = genie;
        var icons = root["appIcons"] as JsonObject ?? new JsonObject();
        icons["enabled"] = m.AppIcons;
        var apps = new JsonObject();
        foreach (var c in m.AppIconChoices) apps[c.Program] = c.IconId;
        icons["apps"] = apps;
        root["appIcons"] = icons;
        root["widgets"] = SaveWidgets(m, root["widgets"] as JsonObject ?? new JsonObject());
        var desktop = root["desktop"] as JsonObject ?? new JsonObject();
        var corners = new JsonObject();
        for (int i = 0; i < SettingsModel.CornerNames.Length; i++)
            corners[SettingsModel.CornerNames[i]] = SettingsModel.CornerActionNames[m.Corners[i]];
        desktop["hotCorners"] = corners;
        desktop["overviewHotkey"] = m.OverviewHotkey;
        root["desktop"] = desktop;
        var appearance = root["appearance"] as JsonObject ?? new JsonObject();
        appearance["darkMode"] = m.DarkModeSchedule;
        appearance["wallpaper"] = m.WallpaperSchedule;
        appearance["dayWallpaper"] = m.DayWallpaper;
        appearance["nightWallpaper"] = m.NightWallpaper;
        appearance["schedule"] = m.FollowSun ? "sun" : "times";
        appearance["dayStart"] = m.DayStart;
        appearance["nightStart"] = m.NightStart;
        root["appearance"] = appearance;
        return root;
    }

    /// <summary>The settings as a file to keep (General → Your settings).</summary>
    public string Export()
    {
        // An offline copy must include even the changes that could not be saved.
        return SettingsTransfer.Export(Flush() ? ReadRoot() : BuildDocument(), Project.Version);
    }

    public string[]? PreviewImport(string text)
    {
        if (!Flush()) throw new IOException(Loc.T("settings.error.unsaved"));
        var current = ReadRoot();
        var next = SettingsTransfer.Import(current, text);
        return next is null ? null : SettingsTransfer.ChangedPages(current, next);
    }

    public bool Import(string text)
    {
        if (!Flush()) throw new IOException(Loc.T("settings.error.unsaved"));
        using var guard = SettingsDocument.Lock(FilePath);
        var settings = SettingsTransfer.Import(ReadRoot(), text);
        if (settings is null) return false;
        Replace(settings);
        return true;
    }

    public void RestoreDefaults()
    {
        if (!Flush()) throw new IOException(Loc.T("settings.error.unsaved"));
        using var guard = SettingsDocument.Lock(FilePath);
        Replace(SettingsTransfer.Defaults(ReadRoot()));
    }

    /// <summary>Where Import and RestoreDefaults keep the settings they replace.</summary>
    public static string BackupPath => FilePath + ".bak";

    // Writes the whole file (the one before kept in BackupPath), shows it and tells MacWin.
    // Throws IOException / UnauthorizedAccessException for the page to show.
    private void Replace(JsonObject root)
    {
        SettingsDocument.Write(FilePath, root, !_hasFile, BackupPath);
        _hasFile = true;
        LoadDocument(root);
        HostControl.NotifyReload();
    }

    /// <summary>The "language" setting, read before any window exists.</summary>
    public static string ReadLanguage()
    {
        try { return Str(SettingsDocument.Read(FilePath) ?? new JsonObject(), "language", "auto"); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            App.Log(ex.Message);
            return "auto";
        }
    }

    // The same defaults as the host (src/host/settings_store.h).
    private static readonly string[] DefaultDevAllowlist = ["notepad.exe", "macwintestwindow.exe"];
    public static readonly string[] DefaultNoInject =
    [
        "robloxplayerbeta.exe", "valorant-win64-shipping.exe", "fortniteclient-win64-shipping.exe",
        "r5apex.exe", "r5apex_dx12.exe", "cs2.exe", "overwatch.exe", "cod.exe", "wow.exe",
        @"\steamapps\common\", @"\epic games\", @"\riot games\", @"\xboxgames\", @"\ea games\",
        @"\ubisoft game launcher\games\", @"\gog galaxy\games\",
    ];

    // Entries are kept (and updated) rather than replaced, so a note being typed keeps its
    // text box when MacWin writes the file.
    private static void SyncWidgets(System.Collections.ObjectModel.ObservableCollection<WidgetEntry> target, JsonArray? items)
    {
        var wanted = new List<(string Id, string Kind, JsonObject Item)>();
        foreach (var node in items ?? new JsonArray())
        {
            if (node is not JsonObject o) continue;
            string id = Str(o, "id", ""), kind = Str(o, "type", "");
            if (id.Length > 0 && System.Array.IndexOf(WidgetEntry.Kinds, kind) >= 0 && wanted.All(w => w.Id != id))
                wanted.Add((id, kind, o));
        }
        for (int i = target.Count - 1; i >= 0; i--)
        {
            if (!wanted.Any(w => w.Id == target[i].Id && w.Kind == target[i].Kind)) target.RemoveAt(i);
        }
        for (int i = 0; i < wanted.Count; i++)
        {
            var (id, kind, o) = wanted[i];
            var entry = target.FirstOrDefault(e => e.Id == id);
            if (entry is null)
            {
                entry = new WidgetEntry { Id = id, Kind = kind };
                target.Insert(i, entry);
            }
            else if (target.IndexOf(entry) != i)
            {
                target.Move(target.IndexOf(entry), i);
            }
            entry.Size = Str(o, "size", "small");
            entry.Theme = Str(o, "theme", "auto");
            entry.Text = Str(o, "text", "");
            entry.Path = Str(o, "path", "");
            entry.Date = Str(o, "date", "");
        }
    }

    private static JsonObject SaveWidgets(SettingsModel m, JsonObject widgets)
    {
        widgets["show"] = m.WidgetsShow;
        widgets["scale"] = (int)m.WidgetScale;
        widgets["units"] = m.Fahrenheit ? "f" : "c";
        widgets["clockSeconds"] = m.ClockSeconds;
        widgets["autoPlace"] = m.AutoPlace;
        if (m.HasPlace)
            widgets["place"] = new JsonObject { ["name"] = m.PlaceName, ["latitude"] = m.PlaceLatitude, ["longitude"] = m.PlaceLongitude };
        else
            widgets.Remove("place");
        var known = widgets["items"] as JsonArray;
        var items = new JsonArray();
        foreach (var w in m.Widgets)
        {
            var item = known?.OfType<JsonObject>().FirstOrDefault(o => Str(o, "id", "") == w.Id)?.DeepClone()
                       as JsonObject ?? new JsonObject();
            item["id"] = w.Id;
            item["type"] = w.Kind;
            item["size"] = w.Size;
            item["theme"] = w.Theme;
            if (w.IsNotes || w.IsCountdown) item["text"] = w.Text;
            if (w.IsPhoto) item["path"] = w.Path;
            if (w.IsCountdown) item["date"] = w.Date;
            items.Add(item);
        }
        widgets["items"] = items;
        return widgets;
    }

    private JsonObject ReadRoot()
    {
        var document = SettingsDocument.Read(FilePath);
        if (document is null && _hasFile) throw new IOException("Settings file disappeared");
        _hasFile = document is not null;
        return document ?? new JsonObject();
    }

    private static bool Bool(JsonObject o, string key, bool fallback) =>
        o[key] is JsonValue v && v.TryGetValue(out bool b) ? b : fallback;

    private static double Num(JsonObject o, string key, double fallback) =>
        o[key] is JsonValue v && v.TryGetValue(out double d) ? d : fallback;

    private static int Effect(JsonObject o, string key, int fallback)
    {
        int i = System.Array.IndexOf(SettingsModel.EffectNames, Str(o, key, ""));
        return i >= 0 ? i : fallback;
    }

    private static string Str(JsonObject o, string key, string fallback) =>
        o[key] is JsonValue v && v.TryGetValue(out string? s) && s is not null ? s : fallback;

    private static IEnumerable<string> Strings(JsonObject o, string key, string[] fallback) =>
        o[key] is JsonArray a
            ? a.Select(n => n is JsonValue v && v.TryGetValue(out string? s) ? s : null).OfType<string>().ToList()
            : fallback;

    private static JsonArray Array(IEnumerable<string> items) => new(items.Select(s => (JsonNode)s).ToArray());
}
