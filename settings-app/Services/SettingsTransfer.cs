// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.IO;
using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace MacWin.Settings;

/// <summary>
/// The settings as a file of their own (General → Your settings): exported to move them to
/// another PC or keep them safe, imported back, or reset. Works on settings.json's content
/// only; SettingsStore reads and writes the file.
/// </summary>
public static class SettingsTransfer
{
    /// <summary>Marks an exported file: anything else is not imported.</summary>
    public const string Marker = "lampwinSettings";

    // What moves between PCs, with the kind of JSON each one is. App icons don't: their
    // pictures are files on this PC (the App icons page saves them as an icon set).
    private static readonly (string Key, JsonValueKind Kind)[] Portable =
    [
        ("settingsVersion", JsonValueKind.Number), ("enabled", JsonValueKind.True), ("devMode", JsonValueKind.True),
        ("devAllowlist", JsonValueKind.Array), ("noInject", JsonValueKind.Array), ("language", JsonValueKind.String),
        ("updates", JsonValueKind.Object), ("genie", JsonValueKind.Object), ("widgets", JsonValueKind.Object),
        ("desktop", JsonValueKind.Object), ("appearance", JsonValueKind.Object), ("island", JsonValueKind.Object),
    ];

    // What "Restore defaults" takes back: animations, corners, updates, the programs left
    // out, hot corners and the light / dark schedule. Widgets, app icons and the language
    // stay (the Privacy and Tweaks pages keep their own backups).
    private static readonly string[] Resettable =
        ["enabled", "devMode", "devAllowlist", "noInject", "updates", "genie", "desktop", "appearance", "island"];

    /// <summary>The file's text; `version` (the app's) says which one wrote it.</summary>
    public static string Export(JsonObject settings, string version)
    {
        var file = new JsonObject { [Marker] = 1, ["exportedBy"] = version };
        foreach (var (key, kind) in Portable)
        {
            if (Fits(settings[key], kind)) file[key] = settings[key]!.DeepClone();
        }
        return SettingsDocument.Serialize(file);
    }

    /// <summary>The settings with an exported file's put in; null when `text` isn't one.
    /// Settings the file doesn't have, or has in a shape MacWin can't read, stay as they are.</summary>
    public static JsonObject? Import(JsonObject settings, string text)
    {
        JsonObject? file;
        try
        {
            file = SettingsDocument.Parse(text);
        }
        catch (InvalidDataException)
        {
            return null;
        }
        if (file[Marker] is not JsonValue marker || !marker.TryGetValue(out int version) || version != 1) return null;
        if (!ValidSections(file)) return null;
        var result = (JsonObject)settings.DeepClone();
        bool any = false;
        foreach (var (key, kind) in Portable)
        {
            if (!Fits(file[key], kind)) continue;
            any = true;
            if (file[key] is JsonObject section && result[key] is JsonObject existing)
                Overlay(existing, section);
            else result[key] = file[key]!.DeepClone();
        }
        if (!any) return null;
        try { _ = SettingsDocument.Serialize(result); }
        catch (InvalidDataException) { return null; }
        return result;
    }

    // Compare the validated overlay, including the individual keys shared by several pages.
    public static string[] ChangedPages(JsonObject current, JsonObject next)
    {
        var changed = new HashSet<string>();
        foreach (var (key, _) in Portable)
        {
            if (JsonNode.DeepEquals(current[key], next[key])) continue;
            if (key == "genie" && next[key] is JsonObject genie)
            {
                var old = current[key] as JsonObject;
                foreach (var (name, value) in genie)
                {
                    if (JsonNode.DeepEquals(old?[name], value)) continue;
                    changed.Add(name switch
                    {
                        "cornerRadius" or "cornerSmoothing" or "windowBorders" => "corners",
                        "excludedPrograms" => "exclusions",
                        _ => "animations",
                    });
                }
            }
            else changed.Add(key switch
            {
                "desktop" or "appearance" => "desktop",
                "island" or "widgets" => key,
                "noInject" => "exclusions",
                _ => "general",
            });
        }
        return SettingsSearch.Pages.Where(changed.Contains).ToArray();
    }

    private static void Overlay(JsonObject target, JsonObject patch)
    {
        foreach (var (key, value) in patch)
        {
            if (value is JsonObject obj && target[key] is JsonObject child) Overlay(child, obj);
            else target[key] = value?.DeepClone();
        }
    }

    private static bool ValidSections(JsonObject root)
    {
        static bool Flags(JsonObject section, params string[] keys) =>
            keys.All(k => !section.ContainsKey(k) || Fits(section[k], JsonValueKind.True));
        static bool Range(JsonObject section, string key, int min, int max) =>
            !section.ContainsKey(key) || (section[key] is JsonValue v && v.TryGetValue<int>(out int n) &&
                                          n >= min && n <= max);
        static bool Choice(JsonObject section, string key, params string[] names) =>
            !section.ContainsKey(key) || (section[key] is JsonValue v && v.TryGetValue<string>(out string? s) &&
                                          names.Contains(s, StringComparer.Ordinal));
        static bool Text(JsonNode? value, out string text)
        {
            text = "";
            if (value is not JsonValue v || !v.TryGetValue<string>(out string? s) || s is null || s.Contains('\0'))
                return false;
            text = s;
            return true;
        }
        if (!Range(root, "settingsVersion", 1, int.MaxValue) || !SettingsDocument.ValidProgramLists(root)) return false;
        if (root["updates"] is JsonObject u && !Flags(u, "check", "autoInstall", "prompt")) return false;
        if (root["genie"] is JsonObject g)
        {
            string[] effects = ["system", "genie", "shatter", "fragments", "zoom"];
            if (!Choice(g, "style", "classic", "modern", "scale") || !Choice(g, "openAnimation", effects) ||
                !Choice(g, "closeAnimation", effects) || !Range(g, "durationMs", 50, 2000) ||
                !Range(g, "openDurationMs", 100, 1500) || !Range(g, "closeDurationMs", 100, 1500) ||
                !Range(g, "unhideDurationMs", 0, 5000) || !Range(g, "meshQuality", 8, 96) ||
                !Range(g, "cornerRadius", 0, 40) || !Range(g, "cornerSmoothing", 0, 100) ||
                !Flags(g, "restoreAnimation", "multiMonitor", "unhideTaskbar", "followSystemMotion",
                       "followEnergySaver", "windowBorders")) return false;
        }
        if (root["island"] is JsonObject i &&
            (!Choice(i, "monitor", "active", "main") || !Flags(i, "enabled", "music", "youtube", "calls",
                "mirroring", "charging", "lowBattery", "airplane", "mobileData", "silent", "output", "hoverExpand")))
            return false;
        if (root["appearance"] is JsonObject appearance)
        {
            if (!Flags(appearance, "wallpaper", "darkMode") || !Choice(appearance, "schedule", "times", "sun"))
                return false;
            foreach (string key in new[] { "dayWallpaper", "nightWallpaper", "dayStart", "nightStart" })
            {
                if (!appearance.ContainsKey(key)) continue;
                if (!Text(appearance[key], out string text)) return false;
                if (key.EndsWith("Start", StringComparison.Ordinal) &&
                    !TimeOnly.TryParseExact(text, ["H:m", "H:mm", "HH:mm"], CultureInfo.InvariantCulture,
                                            DateTimeStyles.None, out _)) return false;
            }
        }
        if (root["desktop"] is JsonObject desktop)
        {
            if (!Flags(desktop, "overviewHotkey")) return false;
            if (desktop.ContainsKey("hotCorners"))
            {
                if (desktop["hotCorners"] is not JsonObject corners) return false;
                foreach (string key in new[] { "topLeft", "topRight", "bottomLeft", "bottomRight" })
                    if (!Choice(corners, key, "none", "overview", "desktop", "taskView", "start", "notifications",
                                "lock", "displayOff", "screenSaver")) return false;
            }
        }
        if (root["widgets"] is not JsonObject widgets) return true;
        if (!Flags(widgets, "show", "clockSeconds", "autoPlace") || !Range(widgets, "scale", 80, 130) ||
            !Choice(widgets, "units", "c", "f")) return false;
        if (widgets.ContainsKey("place"))
        {
            if (widgets["place"] is not JsonObject place || !Text(place["name"], out var name) || name.Length == 0 ||
                place["latitude"] is not JsonValue lat || !lat.TryGetValue<double>(out double y) || Math.Abs(y) > 90 ||
                place["longitude"] is not JsonValue lon || !lon.TryGetValue<double>(out double x) || Math.Abs(x) > 180)
                return false;
        }
        if (!widgets.ContainsKey("items")) return true;
        if (widgets["items"] is not JsonArray items) return false;
        var ids = new HashSet<string>(StringComparer.Ordinal);
        foreach (var item in items)
        {
            if (item is not JsonObject w || !Text(w["id"], out string id) || string.IsNullOrWhiteSpace(id) ||
                !ids.Add(id) || !Text(w["type"], out string type) || type.Length == 0 ||
                !Choice(w, "theme", "auto", "dark", "light") || !Choice(w, "size", "small", "medium", "large") ||
                !Range(w, "row", 0, 999) || !Range(w, "col", 0, 999) || w.ContainsKey("row") != w.ContainsKey("col"))
                return false;
            foreach (string key in new[] { "monitor", "text", "path", "date" })
                if (w.ContainsKey(key) && !Text(w[key], out _)) return false;
            if (Text(w["date"], out string date) && date.Length > 0 &&
                !DateOnly.TryParseExact(date, "yyyy-MM-dd", CultureInfo.InvariantCulture, DateTimeStyles.None, out _))
                return false;
        }
        return true;
    }

    public static JsonObject Defaults(JsonObject settings)
    {
        var result = (JsonObject)settings.DeepClone();
        foreach (string key in Resettable) result.Remove(key);
        return result;
    }

    private static bool Fits(JsonNode? node, JsonValueKind kind)
    {
        var actual = node?.GetValueKind();
        return kind == JsonValueKind.True ? actual is JsonValueKind.True or JsonValueKind.False : actual == kind;
    }
}
