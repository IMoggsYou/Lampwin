// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using Microsoft.Win32;

namespace MacWin.Settings;

/// <summary>
/// "Start with Windows".
///  - Installed copy (Program Files): the "MacWin" scheduled task, which also runs MacWin
///    with administrator rights without a UAC prompt; its logon trigger is the autostart.
///    Changing it re-registers the task, which needs one UAC confirmation. The task
///    belongs to one user: on a PC where it is another account's, this user gets
///    HKCU\...\Run instead (MacWin then runs without administrator rights).
///  - Anywhere else (a development build): HKCU\...\Run, no administrator rights.
/// </summary>
internal static class Autostart
{
    private const string RunKey = @"Software\Microsoft\Windows\CurrentVersion\Run";
    private const string ValueName = "MacWin";
    private const string TaskName = "MacWin";

    public static bool IsInstalled { get; } = IsUnderProgramFiles(HostControl.HostExe);

    /// <summary>Slow-ish (asks the Task Scheduler): call off the UI thread.</summary>
    public static bool IsEnabled()
    {
        if (IsInstalled && QueryTaskXml() is string xml && TaskState(xml) == StartupEntry.Enabled)
            return true;
        using var key = Registry.CurrentUser.OpenSubKey(RunKey);
        return StartupParser.MatchesRun(key?.GetValue(ValueName) as string, HostControl.HostExe);
    }

    public static async Task<bool> SetAsync(bool enabled)
    {
        // The task is this user's (or there is none yet): use it. Another account's
        // task is left alone.
        bool useTask = IsInstalled && await Task.Run(() => QueryTaskXml() is not string xml ||
                                                      TaskState(xml) != StartupEntry.Foreign);
        if (useTask)
        {
            bool ok = await Task.Run(() => RunElevated(enabled ? "--install-task" : "--install-task --no-logon"));
            if (ok) DeleteRunValue();
            return ok;
        }
        using var key = Registry.CurrentUser.CreateSubKey(RunKey);
        if (key.GetValue(ValueName) is { } existing && !StartupParser.MatchesRun(existing as string, HostControl.HostExe))
            return !enabled;
        if (enabled) key.SetValue(ValueName, $"\"{HostControl.HostExe}\" --background");
        else key.DeleteValue(ValueName, throwOnMissingValue: false);
        return true;
    }

    private static void DeleteRunValue()
    {
        using var key = Registry.CurrentUser.OpenSubKey(RunKey, writable: true);
        if (key is not null && StartupParser.MatchesRun(key.GetValue(ValueName) as string, HostControl.HostExe))
            key.DeleteValue(ValueName, throwOnMissingValue: false);
    }

    private static bool RunElevated(string args)
    {
        try
        {
            using var p = Process.Start(new ProcessStartInfo(HostControl.HostExe, args)
            {
                UseShellExecute = true,
                Verb = "runas",
                WindowStyle = ProcessWindowStyle.Hidden,
            });
            if (p is null) return false;
            p.WaitForExit(30000);
            return p.HasExited && p.ExitCode == 0;
        }
        catch (Win32Exception)
        {
            return false;   // UAC prompt declined
        }
    }

    // The task is this user's: schtasks shows its principal as "PC\user", its logon
    // trigger as the SID.
    // Setup runs the probe from a temporary directory on the original user's account.
    // The target path, not this temporary executable, identifies the installed task.
    internal static int SetupChoice(string target)
    {
        if (!Path.IsPathFullyQualified(target) || !IsUnderProgramFiles(target)) return 22;
        string? xml = QueryTaskXml();
        if (xml is null) return 22;
        return TaskState(xml, target) switch
        {
            StartupEntry.Disabled => 20,
            StartupEntry.Enabled => 21,
            _ => 22,
        };
    }

    private static StartupEntry TaskState(string taskXml, string? target = null)
    {
        using var me = System.Security.Principal.WindowsIdentity.GetCurrent();
        return StartupParser.Parse(taskXml, target ?? HostControl.HostExe, me.User?.Value, me.Name);
    }

    private static string? QueryTaskXml()
    {
        try
        {
            using var p = Process.Start(new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "schtasks.exe"),
                                                             $"/Query /TN \"{TaskName}\" /XML")
            {
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardOutput = true,
            });
            if (p is null) return null;
            var output = p.StandardOutput.ReadToEndAsync();
            if (!p.WaitForExit(10000)) {
                p.Kill();
                return "";
            }
            return p.ExitCode == 0 ? output.GetAwaiter().GetResult().Replace("\0", "").TrimStart('\uFEFF') : null;
        }
        catch (Win32Exception)
        {
            return null;
        }
    }

    private static bool IsUnderProgramFiles(string path)
    {
        foreach (var folder in new[] { Environment.SpecialFolder.ProgramFiles, Environment.SpecialFolder.ProgramFilesX86 })
        {
            string root = Environment.GetFolderPath(folder);
            if (root.Length > 0 && path.StartsWith(root.TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase)) return true;
        }
        return false;
    }
}
