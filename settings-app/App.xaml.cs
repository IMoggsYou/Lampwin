// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.IO;
using System.Windows;
using System.Windows.Threading;
using Microsoft.Win32;

namespace MacWin.Settings;

public partial class App : Application
{
    private Mutex? _single;
    private static DateTime _lastReport = DateTime.MinValue;

    /// <summary>--snapshot: the window only draws its pages; nothing on the PC is changed.</summary>
    public static bool Snapshot { get; private set; }

    public static string LogPath { get; } = Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "MacWin", "settings" + BuildChannel.Suffix + ".log");

    protected override void OnStartup(StartupEventArgs e)
    {
        // Setup must verify that the real x64 WPF host can load. Do this before
        // touching preferences, registering the singleton or displaying a window.
        if (e.Args is ["--check-runtime"])
        {
            static bool StableVersion(string path) =>
                Version.TryParse(Path.GetFileName(Path.GetDirectoryName(path)), out var version) &&
                version is { Major: 10, Minor: 0, Build: >= 0 };
            Shutdown(Environment.Is64BitProcess && StableVersion(typeof(Application).Assembly.Location) &&
                     StableVersion(typeof(object).Assembly.Location) ? 0 : 1);
            return;
        }

        if (e.Args is ["--query-startup", var target])
        {
            try { Shutdown(Autostart.SetupChoice(target)); }
            catch (Exception) { Shutdown(22); } // Unknown ownership must leave the task alone.
            return;
        }

        // A bug in this window must never take it down with unsaved changes: log it,
        // tell the user once, keep going.
        DispatcherUnhandledException += (_, args) =>
        {
            Report(args.Exception);
            args.Handled = true;
        };
        AppDomain.CurrentDomain.UnhandledException += (_, args) =>
        {
            if (args.ExceptionObject is Exception ex) Log(ex);
        };
        TaskScheduler.UnobservedTaskException += (_, args) =>
        {
            Log(args.Exception);
            args.SetObserved();
        };

        // --privacy apply|restore: the Privacy page's helper with administrator rights, no window.
        if (ArgValue(e.Args, "--privacy") is not null)
        {
            Shutdown(PrivacyRunner.RunHelper(e.Args));
            return;
        }

        if (ArgValue(e.Args, "--export-icon") is string iconPath)
        {
            Theme.Apply(false);
            IconExport.Save(iconPath);
            Shutdown();
            return;
        }

        // --lang <code>: this run only (screenshots, checking a translation).
        Loc.Apply(ArgValue(e.Args, "--lang") ?? SettingsStore.ReadLanguage());
#if MACWIN_DEV_NAMES
        if (e.Args is ["--installed"])
        {
            bool started = HostControl.ReturnToInstalled();
            if (!started)
                MessageBox.Show(Loc.T("settings.channel.failed"), Project.Name, MessageBoxButton.OK,
                                MessageBoxImage.Warning);
            Shutdown(started ? 0 : 1);
            return;
        }
#endif

        // --record-preview <dir> [--style <name>]: the live preview's genie as PNG frames
        // (README animation).
        if (ArgValue(e.Args, "--record-preview") is string recordDir)
        {
            Theme.Apply(ArgValue(e.Args, "--theme") == "dark");
            PreviewRecorder.Run(recordDir, ArgValue(e.Args, "--style") ?? "modern");
            Shutdown();
            return;
        }

        string? snapshotDir = ArgValue(e.Args, "--snapshot");
        Snapshot = snapshotDir is not null;
        // Settle templates before the first binding. A hidden snapshot window has no
        // reliable composition clock and must never capture an intermediate selection.
        Motion.StaticReview = Snapshot;
        string? page = ArgValue(e.Args, "--page");
        // Snapshots run beside an open settings window; everything else is one window.
        if (snapshotDir is null)
        {
            // The installed Start menu shortcut opens this editor directly.
            // Handle an explicit switch even if this editor is already open.
            if (page is null && !HostControl.IsRunning &&
                (HostControl.PeerRunning || e.Args.Contains("--activate")) && !HostControl.Start())
            {
                MessageBox.Show(Loc.T("settings.channel.failed"), Project.Name, MessageBoxButton.OK,
                                MessageBoxImage.Warning);
                Shutdown(1);
                return;
            }
            _single = new Mutex(true, BuildChannel.Editor, out bool created);
            if (!created)
            {
                Native.ShowOtherInstance(PageIndexOf(page));
                Shutdown();
                return;
            }
        }

        string? themeArg = ArgValue(e.Args, "--theme");
        bool? forced = themeArg == "dark" ? true : themeArg == "light" ? false : null;
        Theme.Apply(forced ?? Theme.SystemIsDark());
        if (forced is null)
        {
            SystemEvents.UserPreferenceChanged += (_, args) =>
            {
                if (args.Category == UserPreferenceCategory.General)
                    Dispatcher.BeginInvoke(() => Theme.Apply(Theme.SystemIsDark()));
            };
        }

        base.OnStartup(e);
        try
        {
            if (!Snapshot) CheckSettingsFile();
            var window = new MainWindow(snapshotDir, page);
            MainWindow = window;
            if (Snapshot)
            {
                // Capture the visual tree without taking focus or appearing in Alt+Tab.
                window.ShowActivated = false;
                window.ShowInTaskbar = false;
                window.Opacity = 0;
                window.IsHitTestVisible = false;
                window.WindowStartupLocation = WindowStartupLocation.Manual;
                window.Left = window.Top = -32000;
            }
            window.Show();
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            Log(ex);
            if (!Snapshot)
                MessageBox.Show(Loc.T("settings.error.settingsFile"), Project.Name, MessageBoxButton.OK,
                                MessageBoxImage.Warning);
            Shutdown(1);
        }
    }

    private static void CheckSettingsFile()
    {
        Directory.CreateDirectory(SettingsStore.Folder);
        try { _ = SettingsDocument.Read(SettingsStore.FilePath); }
        catch (InvalidDataException)
        {
            if (SettingsDocument.Read(SettingsStore.BackupPath) is null ||
                MessageBox.Show(Loc.T("settings.error.recover"), Project.Name, MessageBoxButton.YesNo,
                                MessageBoxImage.Warning, MessageBoxResult.No,
                                Loc.IsRightToLeft ? MessageBoxOptions.RtlReading | MessageBoxOptions.RightAlign : MessageBoxOptions.None)
                    != MessageBoxResult.Yes ||
                !SettingsDocument.Recover(SettingsStore.FilePath)) throw;
            HostControl.NotifyReload();
        }
    }

    protected override void OnExit(ExitEventArgs e)
    {
        _single?.Dispose();
        base.OnExit(e);
    }

    /// <summary>Logs an unexpected error and tells the user (at most every 10 s).</summary>
    public static void Report(Exception ex)
    {
        if (Snapshot)
        {
            Console.Error.WriteLine(ex);
            Current.Shutdown(1);
            return;
        }
        Log(ex);
        if ((DateTime.UtcNow - _lastReport).TotalSeconds < 10) return;
        _lastReport = DateTime.UtcNow;
        try
        {
            MessageBox.Show(Current?.MainWindow ?? new Window(), Loc.F("settings.error.unexpected", LogPath), Project.Name,
                            MessageBoxButton.OK, MessageBoxImage.Warning, MessageBoxResult.OK,
                            Loc.IsRightToLeft ? MessageBoxOptions.RtlReading | MessageBoxOptions.RightAlign : MessageBoxOptions.None);
        }
        catch (InvalidOperationException)
        {
            // Shutting down: the log has it.
        }
    }

    private static void Log(Exception ex) => Log(ex.ToString());

    /// <summary>A line in settings.log (English, like every log).</summary>
    internal static void Log(string message)
    {
        try
        {
            Directory.CreateDirectory(Path.GetDirectoryName(LogPath)!);
            var info = new FileInfo(LogPath);
            if (info.Exists && info.Length > 512 * 1024) info.Delete();   // keep it small
            File.AppendAllText(LogPath, $"{DateTime.Now:yyyy-MM-dd HH:mm:ss} MacWin.Settings {Project.Version}\n{message}\n\n");
        }
        catch (Exception logError) when (logError is IOException or UnauthorizedAccessException)
        {
        }
    }

    // --page for the window that is already open: the same ids as MainWindow.PageIndex.
    private static int PageIndexOf(string? page) =>
        page is null ? -1 : Array.IndexOf(MacWin.Settings.MainWindow.PageIds, page.ToLowerInvariant());

    private static string? ArgValue(string[] args, string name)
    {
        int i = Array.IndexOf(args, name);
        return i >= 0 && i + 1 < args.Length ? args[i + 1] : null;
    }
}
