// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Xml;
using System.Xml.Linq;

namespace MacWin.Settings;

internal enum StartupEntry { Foreign, Disabled, Enabled }

internal static class StartupParser
{
    public static bool Matches(string? command, string exe)
    {
        string? value = command?.Trim();
        return string.Equals(value, exe, StringComparison.OrdinalIgnoreCase) ||
               string.Equals(value, $"\"{exe}\"", StringComparison.OrdinalIgnoreCase);
    }

    public static bool MatchesRun(string? command, string exe) =>
        Matches(command, exe) ||
        string.Equals(command?.Trim(), $"\"{exe}\" --background", StringComparison.OrdinalIgnoreCase);

    public static StartupEntry Parse(string xml, string exe, string? sid, string name)
    {
        XNamespace ns = "http://schemas.microsoft.com/windows/2004/02/mit/task";
        bool Mine(string? id) => !string.IsNullOrWhiteSpace(id) &&
            (id.Equals(sid, StringComparison.OrdinalIgnoreCase) || id.Equals(name, StringComparison.OrdinalIgnoreCase));
        bool Enabled(XElement? node) => node?.Element(ns + "Enabled")?.Value.Trim() is null or "true" or "1";
        XElement root;
        try { root = XElement.Parse(xml); }
        catch (XmlException) { return StartupEntry.Foreign; }
        var principals = root.Element(ns + "Principals")?.Elements(ns + "Principal").ToArray();
        var actions = root.Element(ns + "Actions")?.Elements().ToArray();
        if (root.Name != ns + "Task" || principals is not [var owner] || !Mine(owner.Element(ns + "UserId")?.Value) ||
            actions is not [var action] || action.Name != ns + "Exec" ||
            !Matches(action.Element(ns + "Command")?.Value, exe) ||
            action.Element(ns + "Arguments")?.Value.Trim() is not (null or "" or "--task"))
            return StartupEntry.Foreign;
        bool logon = root.Element(ns + "Triggers")?.Elements(ns + "LogonTrigger")
            .Any(t => Enabled(t) && (t.Element(ns + "UserId") is not { } id || Mine(id.Value))) == true;
        return logon && Enabled(root.Element(ns + "Settings")) ? StartupEntry.Enabled : StartupEntry.Disabled;
    }
}
