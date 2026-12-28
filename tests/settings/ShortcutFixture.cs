// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

namespace MacWin.Settings;

internal sealed partial class ShellLink
{
    // Test assembly only. The shortcut is never launched or placed on the desktop.
    internal static void CreateFixture(string path, string icon)
    {
        using var link = new ShellLink((IShellLinkW)new CShellLink(), path);
        link._link.SetPath(Environment.ProcessPath!);
        link.IconLocation = icon;
        link.Save();
    }
}
