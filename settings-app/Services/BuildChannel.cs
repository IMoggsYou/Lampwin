// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

namespace MacWin.Settings;

// Keep in sync with src/common/names.h. The user-facing developer options
// are independent of the build channel selected by the CMake preset.
internal static class BuildChannel
{
#if MACWIN_DEV_NAMES
    public const string Prefix = "Dev_";
    public const string Peer = "";
    public const string Suffix = "-dev";
#else
    public const string Prefix = "";
    public const string Peer = "Dev_";
    public const string Suffix = "";
#endif
    public const string Host = "MacWinHost_" + Prefix + "v1";
    public const string OtherHost = "MacWinHost_" + Peer + "v1";
    public const string Messages = "MacWin_" + Prefix;
    public const string Editor = @"Local\MacWin_" + Prefix + "SettingsApp_v1";

    public static string Caption(string caption) =>
        Prefix.Length == 0 ? caption : Loc.F("settings.channel.dev", caption);
}
