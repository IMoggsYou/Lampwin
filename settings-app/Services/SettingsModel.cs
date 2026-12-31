// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Collections.ObjectModel;
using System.Collections.Specialized;
using System.ComponentModel;
using System.Runtime.CompilerServices;

namespace MacWin.Settings;

/// <summary>A program (lowercase file name) and the library icon it shows.</summary>
public sealed record AppIconChoice(string Program, string IconId);

/// <summary>Everything the pages bind to. Mirrors settings.json (see SettingsStore).</summary>
public sealed class SettingsModel : INotifyPropertyChanged
{
    public event PropertyChangedEventHandler? PropertyChanged;
    /// <summary>Any user-visible value changed (properties or list contents).</summary>
    public event Action? Changed;

    public SettingsModel()
    {
        foreach (var list in new[] { DevAllowlist, NoInject, Excluded })
            list.CollectionChanged += (_, _) => Changed?.Invoke();
        AppIconChoices.CollectionChanged += (_, _) => Changed?.Invoke();
        Widgets.CollectionChanged += (_, e) =>
        {
            foreach (WidgetEntry w in e.OldItems ?? Array.Empty<WidgetEntry>()) w.Changed -= OnWidgetChanged;
            foreach (WidgetEntry w in e.NewItems ?? Array.Empty<WidgetEntry>()) w.Changed += OnWidgetChanged;
            Raise(nameof(HasWidgets));
            Changed?.Invoke();
        };
    }

    private void OnWidgetChanged() => Changed?.Invoke();

    private bool _appIcons = true;
    /// <summary>Programs show the icons chosen on the App icons page.</summary>
    public bool AppIcons { get => _appIcons; set => Set(ref _appIcons, value); }

    /// <summary>Which library icon each program shows ("appIcons.apps" in settings.json).
    /// The files themselves are in AppIconStore's folders.</summary>
    public ObservableCollection<AppIconChoice> AppIconChoices { get; } = new();

    /// <summary>The widgets on the desktop, in the order they were added.</summary>
    public ObservableCollection<WidgetEntry> Widgets { get; } = new();
    public bool HasWidgets => Widgets.Count > 0;

    private bool _widgetsShow = true;
    public bool WidgetsShow { get => _widgetsShow; set => Set(ref _widgetsShow, value); }

    private double _widgetScale = 100;
    /// <summary>Percent of the normal widget size.</summary>
    public double WidgetScale { get => _widgetScale; set => Set(ref _widgetScale, Math.Round(Math.Clamp(value, 80, 130))); }

    private bool _fahrenheit;
    public bool Fahrenheit
    {
        get => _fahrenheit;
        set
        {
            if (Set(ref _fahrenheit, value)) Raise(nameof(UnitIndex));
        }
    }
    /// <summary>0 = °C, 1 = °F (the segmented control).</summary>
    public int UnitIndex { get => _fahrenheit ? 1 : 0; set => Fahrenheit = value == 1; }

    private bool _clockSeconds = true;
    public bool ClockSeconds { get => _clockSeconds; set => Set(ref _clockSeconds, value); }

    /// <summary>The weather's place: its name and coordinates (from Open-Meteo's search).</summary>
    public string PlaceName { get; private set; } = "";
    public double PlaceLatitude { get; private set; }
    public double PlaceLongitude { get; private set; }
    public bool HasPlace => PlaceName.Length > 0;

    private bool _autoPlace = true;
    /// <summary>The weather where Windows says this PC is; the chosen place when that isn't known.</summary>
    public bool AutoPlace
    {
        get => _autoPlace;
        set
        {
            if (Set(ref _autoPlace, value)) Raise(nameof(PlaceRowDescription));
        }
    }

    /// <summary>The chosen place, or (with "my location") what it is used for.</summary>
    public string PlaceRowDescription => !_autoPlace
        ? (HasPlace ? PlaceName : Loc.T("settings.widgets.place.none"))
        : HasPlace ? Loc.F("settings.widgets.place.fallback", PlaceName) : Loc.T("settings.widgets.place.fallbackNone");

    public void SetPlace(string name, double latitude, double longitude)
    {
        if (name == PlaceName && latitude == PlaceLatitude && longitude == PlaceLongitude) return;
        PlaceName = name;
        PlaceLatitude = latitude;
        PlaceLongitude = longitude;
        Raise(nameof(PlaceName));
        Raise(nameof(HasPlace));
        Raise(nameof(PlaceRowDescription));
        Changed?.Invoke();
    }

    private bool _enabled = true;
    public bool Enabled { get => _enabled; set => Set(ref _enabled, value); }

    private bool _devMode;
    public bool DevMode { get => _devMode; set => Set(ref _devMode, value); }

    public ObservableCollection<string> DevAllowlist { get; } = new();
    public ObservableCollection<string> NoInject { get; } = new();
    public ObservableCollection<string> Excluded { get; } = new();

    private int _style = 1;   // classic
    /// <summary>0 = modern (Potassiumuncher), 1 = classic (original), 2 = scale.</summary>
    public int Style
    {
        get => _style;
        set
        {
            if (Set(ref _style, Math.Clamp(value, 0, StyleNames.Length - 1)))
            {
                Raise(nameof(IsModern));
                Raise(nameof(StyleDescription));
            }
        }
    }
    /// <summary>settings.json names of the styles, by index.</summary>
    public static readonly string[] StyleNames = { "modern", "classic", "scale" };
    public bool IsModern => _style == 0;
    public string StyleDescription => Loc.T($"settings.animations.style.{StyleNames[_style]}.description");

    private double _durationMs = 450;
    public double DurationMs { get => _durationMs; set => Set(ref _durationMs, Math.Round(Math.Clamp(value, 50, 2000))); }

    private double _meshQuality = 48;
    public double MeshQuality { get => _meshQuality; set => Set(ref _meshQuality, Math.Round(Math.Clamp(value, 8, 96))); }

    private double _cornerRadius = 15;
    /// <summary>Window corner radius, px at 100 % scaling (genie, every window, this window).</summary>
    public double CornerRadius { get => _cornerRadius; set => Set(ref _cornerRadius, Math.Round(Math.Clamp(value, 0, 40))); }

    private double _cornerSmoothing = 100;
    /// <summary>Figma-style corner smoothing in percent: 0 = Windows 11, 100 = macOS squircle.</summary>
    public double CornerSmoothing
    {
        get => _cornerSmoothing;
        set
        {
            if (Set(ref _cornerSmoothing, Math.Round(Math.Clamp(value, 0, 100)))) Raise(nameof(CornerShape));
        }
    }

    private bool _windowBorders = true;
    /// <summary>The thin line around every window.</summary>
    public bool WindowBorders { get => _windowBorders; set => Set(ref _windowBorders, value); }

    // The island (settings.json "island"; the host's island::Config).
    private bool _islandEnabled = true, _islandMusic = true, _islandCalls = true, _islandMirroring = true,
        _islandCharging = true, _islandLowBattery = true, _islandAirplane = true, _islandMobileData = true,
        _islandSilent = true, _islandOutput = true, _islandHoverExpand = true;
    private int _islandMonitor;
    public bool IslandEnabled { get => _islandEnabled; set => Set(ref _islandEnabled, value); }
    public bool IslandMusic { get => _islandMusic; set => Set(ref _islandMusic, value); }

    private bool _islandYouTube;
    /// <summary>YouTube videos count as music too, in the island and the Now playing widget.</summary>
    public bool IslandYouTube { get => _islandYouTube; set => Set(ref _islandYouTube, value); }
    public bool IslandCalls { get => _islandCalls; set => Set(ref _islandCalls, value); }
    public bool IslandMirroring { get => _islandMirroring; set => Set(ref _islandMirroring, value); }
    public bool IslandCharging { get => _islandCharging; set => Set(ref _islandCharging, value); }
    public bool IslandLowBattery { get => _islandLowBattery; set => Set(ref _islandLowBattery, value); }
    public bool IslandAirplane { get => _islandAirplane; set => Set(ref _islandAirplane, value); }
    public bool IslandMobileData { get => _islandMobileData; set => Set(ref _islandMobileData, value); }
    public bool IslandSilent { get => _islandSilent; set => Set(ref _islandSilent, value); }
    public bool IslandOutput { get => _islandOutput; set => Set(ref _islandOutput, value); }
    public bool IslandHoverExpand { get => _islandHoverExpand; set => Set(ref _islandHoverExpand, value); }
    /// <summary>0: the main monitor, 1: the monitor of the window in front.</summary>
    public int IslandMonitor { get => _islandMonitor; set => Set(ref _islandMonitor, Math.Clamp(value, 0, 1)); }

    /// <summary>0 = Windows 11 (round, 8 px), 1 = macOS (squircle, 15 px).</summary>
    public int CornerShape
    {
        get => _cornerSmoothing > 0 ? 1 : 0;
        set
        {
            if (value == CornerShape) return;
            CornerSmoothing = value == 1 ? 100 : 0;
            CornerRadius = value == 1 ? 15 : 8;
        }
    }

    private bool _restore = true;
    public bool Restore { get => _restore; set => Set(ref _restore, value); }

    /// <summary>settings.json names of the open / close effects, in segment order.</summary>
    public static readonly string[] EffectNames = ["system", "genie", "shatter", "fragments", "zoom"];

    private int _openEffect = 1;
    /// <summary>0 = Windows, 1 = genie, 2 = shatter, 3 = fragments (the pieces fly together), 4 = zoom.</summary>
    public int OpenEffect
    {
        get => _openEffect;
        set
        {
            if (Set(ref _openEffect, Math.Clamp(value, 0, EffectNames.Length - 1)))
            {
                Raise(nameof(OpenDescription));
                Raise(nameof(HasOpenEffect));
            }
        }
    }
    public bool HasOpenEffect => _openEffect != 0;
    public string OpenDescription => Loc.T(_openEffect switch
    {
        1 => "settings.animations.open.genie.description",
        2 => "settings.animations.open.shatter.description",
        3 => "settings.animations.open.fragments.description",
        4 => "settings.animations.open.zoom.description",
        _ => "settings.animations.effect.windows.description",
    });

    private int _closeEffect = 1;
    /// <summary>0 = Windows, 1 = genie, 2 = shatter, 3 = fragments, 4 = zoom.</summary>
    public int CloseEffect
    {
        get => _closeEffect;
        set
        {
            if (Set(ref _closeEffect, Math.Clamp(value, 0, EffectNames.Length - 1)))
            {
                Raise(nameof(CloseDescription));
                Raise(nameof(HasCloseEffect));
            }
        }
    }
    public bool HasCloseEffect => _closeEffect != 0;
    public string CloseDescription => Loc.T(_closeEffect switch
    {
        1 => "settings.animations.close.genie.description",
        2 => "settings.animations.close.shatter.description",
        3 => "settings.animations.close.fragments.description",
        4 => "settings.animations.close.zoom.description",
        _ => "settings.animations.effect.windows.description",
    });

    private double _openDurationMs = 450;
    public double OpenDurationMs { get => _openDurationMs; set => Set(ref _openDurationMs, Math.Round(Math.Clamp(value, 100, 1500))); }

    private double _closeDurationMs = 400;
    public double CloseDurationMs { get => _closeDurationMs; set => Set(ref _closeDurationMs, Math.Round(Math.Clamp(value, 100, 1500))); }

    private bool _multiMonitor;
    public bool MultiMonitor { get => _multiMonitor; set => Set(ref _multiMonitor, value); }

    private bool _followSystemMotion = true;
    /// <summary>Windows' animation effects off = no window animations from MacWin.</summary>
    public bool FollowSystemMotion { get => _followSystemMotion; set => Set(ref _followSystemMotion, value); }

    private bool _followEnergySaver = true;
    /// <summary>Windows' energy saver on = no window animations from MacWin.</summary>
    public bool FollowEnergySaver { get => _followEnergySaver; set => Set(ref _followEnergySaver, value); }

    /// <summary>settings.json names of the hot corner actions, in list order (the host's CornerAction).</summary>
    public static readonly string[] CornerActionNames =
        ["none", "overview", "desktop", "taskView", "start", "notifications", "lock", "displayOff", "screenSaver"];
    /// <summary>settings.json names of the corners: top left, top right, bottom left, bottom right.</summary>
    public static readonly string[] CornerNames = ["topLeft", "topRight", "bottomLeft", "bottomRight"];

    private int _cornerTopLeft, _cornerTopRight, _cornerBottomLeft, _cornerBottomRight;
    /// <summary>What each hot corner does: an index into <see cref="CornerActionNames"/>.</summary>
    public int CornerTopLeft { get => _cornerTopLeft; set => SetCorner(ref _cornerTopLeft, value); }
    public int CornerTopRight { get => _cornerTopRight; set => SetCorner(ref _cornerTopRight, value); }
    public int CornerBottomLeft { get => _cornerBottomLeft; set => SetCorner(ref _cornerBottomLeft, value); }
    public int CornerBottomRight { get => _cornerBottomRight; set => SetCorner(ref _cornerBottomRight, value); }

    /// <summary>The four corners in <see cref="CornerNames"/> order.</summary>
    public int[] Corners
    {
        get => [_cornerTopLeft, _cornerTopRight, _cornerBottomLeft, _cornerBottomRight];
        set
        {
            CornerTopLeft = value[0];
            CornerTopRight = value[1];
            CornerBottomLeft = value[2];
            CornerBottomRight = value[3];
        }
    }

    private bool SetCorner(ref int field, int value, [CallerMemberName] string? name = null) =>
        Set(ref field, Math.Clamp(value, 0, CornerActionNames.Length - 1), name);

    private bool _overviewHotkey;
    /// <summary>Ctrl+Alt+Up shows the window overview.</summary>
    public bool OverviewHotkey { get => _overviewHotkey; set => Set(ref _overviewHotkey, value); }

    private bool _darkModeSchedule;
    /// <summary>Windows switches to dark mode at night and back to light mode in the morning.</summary>
    public bool DarkModeSchedule
    {
        get => _darkModeSchedule;
        set
        {
            if (Set(ref _darkModeSchedule, value)) Raise(nameof(HasSchedule));
        }
    }

    private bool _wallpaperSchedule;
    /// <summary>The wallpaper changes between <see cref="DayWallpaper"/> and <see cref="NightWallpaper"/>.</summary>
    public bool WallpaperSchedule
    {
        get => _wallpaperSchedule;
        set
        {
            if (Set(ref _wallpaperSchedule, value)) Raise(nameof(HasSchedule));
        }
    }

    public bool HasSchedule => _darkModeSchedule || _wallpaperSchedule;

    private string _dayWallpaper = "";
    public string DayWallpaper
    {
        get => _dayWallpaper;
        set
        {
            if (Set(ref _dayWallpaper, value ?? "")) Raise(nameof(DayWallpaperName));
        }
    }

    private string _nightWallpaper = "";
    public string NightWallpaper
    {
        get => _nightWallpaper;
        set
        {
            if (Set(ref _nightWallpaper, value ?? "")) Raise(nameof(NightWallpaperName));
        }
    }

    public string DayWallpaperName => WallpaperName(_dayWallpaper);
    public string NightWallpaperName => WallpaperName(_nightWallpaper);

    private static string WallpaperName(string path) =>
        path.Length > 0 ? System.IO.Path.GetFileName(path) : Loc.T("settings.desktop.wallpaper.none");

    private bool _followSun = true;
    /// <summary>Sunrise and sunset where the PC is (else <see cref="DayStart"/> and <see cref="NightStart"/>).</summary>
    public bool FollowSun
    {
        get => _followSun;
        set
        {
            if (Set(ref _followSun, value))
            {
                Raise(nameof(ScheduleIndex));
                Raise(nameof(UsesTimes));
            }
        }
    }
    /// <summary>0 = sunrise and sunset, 1 = two times of day (the segmented control).</summary>
    public int ScheduleIndex { get => _followSun ? 0 : 1; set => FollowSun = value == 0; }
    public bool UsesTimes => !_followSun;

    private string _dayStart = "07:00";
    /// <summary>"HH:mm": the day starts (with <see cref="FollowSun"/> off, or where the PC isn't known).</summary>
    public string DayStart { get => _dayStart; set => Set(ref _dayStart, NormalizeTime(value, _dayStart)); }

    private string _nightStart = "19:00";
    public string NightStart { get => _nightStart; set => Set(ref _nightStart, NormalizeTime(value, _nightStart)); }

    /// <summary>"7:5" or "07:05" -> "07:05"; anything else keeps <paramref name="fallback"/>.</summary>
    public static string NormalizeTime(string? text, string fallback) =>
        TimeOnly.TryParseExact(text?.Trim(' ', '\t', '\r', '\n', '\v', '\f') ?? "", ["H:m", "HH:mm", "H:mm", "HH:m"], System.Globalization.CultureInfo.InvariantCulture,
                               System.Globalization.DateTimeStyles.None, out var t)
            ? t.ToString("HH:mm", System.Globalization.CultureInfo.InvariantCulture)
            : fallback;

    private bool _unhideTaskbar = true;
    public bool UnhideTaskbar { get => _unhideTaskbar; set => Set(ref _unhideTaskbar, value); }

    private double _unhideDurationMs = 450;
    public double UnhideDurationMs { get => _unhideDurationMs; set => Set(ref _unhideDurationMs, Math.Round(Math.Clamp(value, 0, 5000))); }

    private bool _autostart;
    private bool _startupBusy, _startupFailed;
    public bool CanChangeStartup => !_startupBusy;

    /// <summary>Not part of settings.json: the scheduled task or HKCU\...\Run (see Autostart).
    /// The switch follows what really happened (e.g. a declined UAC prompt flips it back).</summary>
    public bool Autostart
    {
        get => _autostart;
        set
        {
            if (_autostart == value || _startupBusy || App.Snapshot) return;
            if (!SuppressSideEffects) _ = SyncStartupAsync(value);
        }
    }

    public string AutostartDescription => Loc.T(_startupBusy ? "settings.general.status.busy"
        : _startupFailed ? "settings.general.operationFailed" : MacWin.Settings.Autostart.IsInstalled
        ? "settings.general.autostart.description.installed"
        : "settings.general.autostart.description");

    private string _language = "auto";
    /// <summary>"auto" (the Windows display language) or one of <see cref="Loc.Languages"/>.</summary>
    public string Language
    {
        get => _language;
        set => Set(ref _language, string.IsNullOrEmpty(value) ? "auto" : value);
    }

    private bool _updateCheck = true;
    /// <summary>MacWin asks GitHub once a day whether a new version is out.</summary>
    public bool UpdateCheck { get => _updateCheck; set => Set(ref _updateCheck, value); }

    private bool _updateAutoInstall = true;
    /// <summary>New versions are installed without asking.</summary>
    public bool UpdateAutoInstall { get => _updateAutoInstall; set => Set(ref _updateAutoInstall, value); }

    private bool _updatePrompt = true;
    /// <summary>Without automatic installs: the settings window offers a new version when it opens.</summary>
    public bool UpdatePrompt { get => _updatePrompt; set => Set(ref _updatePrompt, value); }

    public Task RefreshAutostartAsync() => SyncStartupAsync(null);

    // Keep the last confirmed state while the scheduler or UAC is answering.
    // Always notify the binding, including when a cancelled change leaves it unchanged.
    private async Task SyncStartupAsync(bool? request)
    {
        if (_startupBusy || App.Snapshot) return;
        _startupBusy = true;
        Raise(nameof(CanChangeStartup));
        Raise(nameof(AutostartDescription));
        try
        {
            bool accepted = request is null || await MacWin.Settings.Autostart.SetAsync(request.Value);
            _autostart = await Task.Run(MacWin.Settings.Autostart.IsEnabled);
            _startupFailed = !accepted || (request.HasValue && request != _autostart);
        }
        catch (Exception ex) when (ex is System.ComponentModel.Win32Exception or UnauthorizedAccessException
                                   or System.IO.IOException or InvalidOperationException or System.Security.SecurityException)
        {
            _startupFailed = true;
            App.Log($"Startup: {ex.Message}");
        }
        finally
        {
            _startupBusy = false;
            Raise(nameof(Autostart));
            Raise(nameof(CanChangeStartup));
            Raise(nameof(AutostartDescription));
        }
    }

    /// <summary>Set while the store fills the model from disk.</summary>
    internal bool SuppressSideEffects { get; set; }

    public static void Replace(ObservableCollection<string> target, IEnumerable<string> items)
    {
        target.Clear();
        foreach (var item in items) target.Add(item);
    }

    private bool Set<T>(ref T field, T value, [CallerMemberName] string? name = null)
    {
        if (EqualityComparer<T>.Default.Equals(field, value)) return false;
        field = value;
        Raise(name);
        Changed?.Invoke();
        return true;
    }

    private void Raise([CallerMemberName] string? name = null) =>
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
}
