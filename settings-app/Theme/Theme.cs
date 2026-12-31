// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Windows;
using System.Windows.Media;
using Microsoft.Win32;

namespace MacWin.Settings;

/// <summary>
/// macOS-style light / dark palettes. Every brush is published under a "Brush.*" key and
/// used through DynamicResource, so switching the system theme recolors the app live.
/// </summary>
public static class Theme
{
    static Theme()
    {
        SystemParameters.StaticPropertyChanged += (_, e) =>
        {
            if (e.PropertyName == nameof(SystemParameters.HighContrast)) Apply(IsDark);
        };
    }

    public static bool IsDark { get; private set; }
    public static event Action? Changed;

    public static bool SystemIsDark()
    {
        using var key = Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize");
        return key?.GetValue("AppsUseLightTheme") is int v && v == 0;
    }

    public static void Apply(bool dark)
    {
        IsDark = dark;
        var palette = dark ? Dark : Light;
        var resources = Application.Current.Resources;
        foreach (var (key, hex) in palette)
        {
            Color color = (Color)ColorConverter.ConvertFromString(hex);
            if (SystemParameters.HighContrast)
                color = key switch
                {
                    "Text" or "TextSecondary" or "TextTertiary" or "Accent" or "Good" or "Bad" or
                    "ControlBorder" or "FieldBorder" or "FocusRing" or "WindowOutline" or "Separator" or
                    "GroupBorder" or "ScrollThumb" or "ToggleOff" => SystemColors.WindowTextColor,
                    "AccentFill" or "AccentHover" or "AccentPressed" or "ListSelected" => SystemColors.HighlightColor,
                    "OnAccent" => SystemColors.HighlightTextColor,
                    "Knob" => SystemColors.HighlightTextColor,
                    _ => SystemColors.WindowColor,
                };
            var brush = new SolidColorBrush(color);
            brush.Freeze();
            resources["Brush." + key] = brush;
        }
        Changed?.Invoke();
    }

    public static Color Color(string key) =>
        Application.Current.Resources["Brush." + key] is SolidColorBrush b ? b.Color : Colors.Transparent;

    private static readonly (string, string)[] Light =
    {
        ("OnAccent", "#FFFFFFFF"),
        ("WindowBg", "#FFF6F7F9"),
        ("WindowBase", "#FFE9EDF3"),
        ("WindowOutline", "#2E000000"),
        ("Sidebar", "#99ECECF0"),
        ("Group", "#FFFFFFFF"),
        ("GroupBorder", "#FFDCE1E8"),
        ("Separator", "#FFE5E5EA"),
        ("Text", "#FF1D1D1F"),
        ("TextSecondary", "#FF5C6069"),
        ("TextTertiary", "#FF686A70"),
        ("Accent", "#FF0064CC"),
        ("AccentFill", "#FF0064CC"),
        ("AccentHover", "#FF006BD9"),
        ("AccentPressed", "#FF0053AC"),
        ("Control", "#FFFFFFFF"),
        ("ControlBorder", "#FFCFCFD4"),
        ("ControlHover", "#FFF4F4F6"),
        ("ControlPressed", "#FFE6E6EA"),
        ("ToggleOff", "#FFDCE1E8"),
        ("Knob", "#FFFFFFFF"),
        ("SegmentBg", "#FFE6E6EB"),
        ("SegmentPill", "#FFFFFFFF"),
        ("SidebarHover", "#12000000"),
        ("Field", "#FFFFFFFF"),
        ("FieldBorder", "#FFBBC0C8"),
        ("FocusRing", "#59007AFF"),
        ("ScrollThumb", "#59000000"),
        ("TrafficInactive", "#FFD5D5D9"),
        ("ListHover", "#0A000000"),
        ("ListSelected", "#24007AFF"),
        ("Good", "#FF34C759"),
        ("Bad", "#FFFF3B30"),
    };

    private static readonly (string, string)[] Dark =
    {
        ("OnAccent", "#FFFFFFFF"),
        ("WindowBg", "#FF1E1F22"),
        ("WindowBase", "#FF25262A"),
        ("WindowOutline", "#38FFFFFF"),
        ("Sidebar", "#8C262629"),
        ("Group", "#FF2A2C30"),
        ("GroupBorder", "#FF3D4045"),
        ("Separator", "#FF393C42"),
        ("Text", "#FFF6F7F9"),
        ("TextSecondary", "#FFB8BCC6"),
        ("TextTertiary", "#FFADB1B9"),
        ("Accent", "#FF86BEFF"),
        ("AccentFill", "#FF1262C6"),
        ("AccentHover", "#FF096CDC"),
        ("AccentPressed", "#FF0757AC"),
        ("Control", "#FF393C42"),
        ("ControlBorder", "#FF535961"),
        ("ControlHover", "#FF444447"),
        ("ControlPressed", "#FF505053"),
        ("ToggleOff", "#FF3C3C3F"),
        ("Knob", "#FFF2F2F2"),
        ("SegmentBg", "#FF333336"),
        ("SegmentPill", "#FF5C5C60"),
        ("SidebarHover", "#14FFFFFF"),
        ("Field", "#FF34363B"),
        ("FieldBorder", "#FF48484A"),
        ("FocusRing", "#800A84FF"),
        ("ScrollThumb", "#66FFFFFF"),
        ("TrafficInactive", "#FF4B4B4E"),
        ("ListHover", "#0FFFFFFF"),
        ("ListSelected", "#330A84FF"),
        ("Good", "#FF30D158"),
        ("Bad", "#FFFF453A"),
    };
}
