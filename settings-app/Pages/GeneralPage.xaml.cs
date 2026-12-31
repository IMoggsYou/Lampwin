// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.IO;
using System.Windows;
using System.Windows.Controls;
using Microsoft.Win32;

namespace MacWin.Settings.Pages;

public sealed record LanguageOption(string Code, string Name)
{
    public override string ToString() => Name;
}

public partial class GeneralPage : UserControl
{
    private DateTime _stamp;
    private long _ackDeadline;
    private bool _operationFailed;
    private FileSystemWatcher? _updateWatcher;
    private UpdateState _update = App.Snapshot ? new("idle", null, null, null, null) : UpdateClient.Read();
    private bool _busy;

    public GeneralPage()
    {
        InitializeComponent();
        // "Automatic", then every language in its own name.
        var options = new List<LanguageOption> { new("auto", Loc.T("settings.general.language.auto")) };
        options.AddRange(Loc.Languages.Select(code => new LanguageOption(code, Loc.NativeName(code))));
        LanguageBox.ItemsSource = options;

        Loaded += (_, _) =>
        {
            UpdateStatus();
            if (App.Snapshot) return;
            WatchUpdateState();
            RefreshStatus();
        };
        Unloaded += (_, _) =>
        {
            _updateWatcher?.Dispose();
            _updateWatcher = null;
        };
    }

    private void WatchUpdateState()
    {
        try
        {
            string dir = Path.GetDirectoryName(UpdateClient.StatePath)!;
            Directory.CreateDirectory(dir);
            _updateWatcher = new FileSystemWatcher(dir, Path.GetFileName(UpdateClient.StatePath))
            {
                NotifyFilter = NotifyFilters.LastWrite | NotifyFilters.FileName,
                EnableRaisingEvents = true,
            };
            FileSystemEventHandler changed = (_, _) => Dispatcher.BeginInvoke(() =>
            {
                if (IsLoaded) RefreshStatus();
            });
            _updateWatcher.Changed += changed;
            _updateWatcher.Created += changed;
            _updateWatcher.Renamed += (s, e) => changed(s, e);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException)
        {
            _updateWatcher?.Dispose();
            _updateWatcher = null;
        }
    }

    internal void RefreshStatus()
    {
        if (!App.Snapshot)
        {
            try
            {
                DateTime stamp = File.GetLastWriteTimeUtc(UpdateClient.StatePath);
                if (stamp != _stamp)
                {
                    var state = UpdateClient.Read();
                    // A partial write returns idle. Leave the stamp dirty so the poll retries.
                    if (state.Status != "idle" || !File.Exists(UpdateClient.StatePath))
                    {
                        _stamp = stamp;
                        _update = state;
                        _ackDeadline = 0;
                    }
                }
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
            if (_ackDeadline != 0 && (Environment.TickCount64 >= _ackDeadline || !HostControl.IsRunning))
            {
                _update = _update with { Status = _update.Status == "checking" ? "failed" : "failedInstall" };
                _ackDeadline = 0;
            }
        }
        UpdateStatus();
    }

    private void UpdateStatus()
    {
        bool running = App.Snapshot || HostControl.IsRunning;
        StatusRow.Description = Loc.T(_busy ? "settings.general.status.busy"
            : _operationFailed ? "settings.general.operationFailed"
            : !running ? "settings.general.status.stopped"
            : !App.Snapshot && HostControl.IsElevated ? "settings.general.status.elevated"
            : "settings.general.status.normal");
        StartButton.Visibility = running ? Visibility.Collapsed : Visibility.Visible;
        RestartButton.Visibility = running ? Visibility.Visible : Visibility.Collapsed;
        StopButton.Visibility = running ? Visibility.Visible : Visibility.Collapsed;
        StartButton.IsEnabled = RestartButton.IsEnabled = StopButton.IsEnabled = !_busy;
        UpdateUpdateRow(running);
    }

    private void UpdateUpdateRow(bool running)
    {
        var u = _update;
        string latest = u.Latest ?? "";
        bool available = running && u.Status is "available" or "failedInstall" && latest.Length > 0;
        bool working = running && u.Status is "checking" or "downloading" or "installing";
        UpdateRow.Title = !running ? Loc.T("settings.general.updates.status.hostStopped")
            : u.Status switch
            {
                "checking" => Loc.T("settings.general.updates.status.checking"),
                "downloading" => Loc.F("settings.general.updates.status.downloading", latest),
                "installing" => Loc.F("settings.general.updates.status.installing", latest),
                "available" => Loc.F("settings.general.updates.status.available", latest),
                "failed" => Loc.T("settings.general.updates.status.failed"),
                "failedInstall" => Loc.T("settings.general.updates.status.failedInstall"),
                "unusable" => Loc.T("settings.general.updates.status.unusable"),
                "upToDate" => Loc.F("settings.general.updates.status.upToDate", u.Current ?? Project.Version),
                _ => Loc.T("settings.general.updates.status.never"),
            };
        UpdateRow.Description = u.LastCheck is DateTime t
            ? Loc.F("settings.general.updates.lastCheck", t.ToString("g", System.Globalization.CultureInfo.CurrentCulture))
            : null;
        InstallButton.Content = Loc.F("settings.general.updates.install", latest);
        InstallButton.Visibility = WhatsNewButton.Visibility = available ? Visibility.Visible : Visibility.Collapsed;
        CheckButton.IsEnabled = !working && !_busy;   // with MacWin stopped, the check starts it
        InstallButton.IsEnabled = !working && !_busy;
    }

    private async Task Run(Func<Task<bool>> action)
    {
        if (_busy || App.Snapshot) return;
        _operationFailed = false;
        _busy = true;
        UpdateStatus();
        try
        {
            _operationFailed = !await action();
        }
        catch (Exception ex)
        {
            App.Report(ex);
        }
        finally
        {
            _busy = false;
            UpdateStatus();
        }
    }

    private async void Start_Click(object sender, RoutedEventArgs e) => await Run(HostControl.EnsureRunningAsync);

    private async void Restart_Click(object sender, RoutedEventArgs e) => await Run(HostControl.RestartAsync);

    private async void Stop_Click(object sender, RoutedEventArgs e) => await Run(HostControl.StopAsync);

    // MacWin is the one that asks GitHub: when it isn't running, the button starts it first.
    private async void Check_Click(object sender, RoutedEventArgs e)
    {
        if (!HostControl.IsRunning)
        {
            await Run(HostControl.EnsureRunningAsync);
            if (!HostControl.IsRunning) return;
        }
        RequestUpdate(false);
    }

    internal void RequestUpdate(bool install)
    {
        if (App.Snapshot || _busy || _ackDeadline != 0) return;
        RefreshStatus();
        if (HostControl.IsRunning && _update.Status is "checking" or "downloading" or "installing") return;
        bool sent = install ? UpdateClient.Install() : UpdateClient.CheckNow();
        _ackDeadline = sent ? Environment.TickCount64 + 10000 : 0;
        _update = _update with { Status = install ? (sent ? "downloading" : "failedInstall")
                                                  : (sent ? "checking" : "failed") };
        UpdateStatus();
        UpdateRow.BringIntoView();
    }

    private void Install_Click(object sender, RoutedEventArgs e) => RequestUpdate(true);

    private SettingsStore? Store => (Window.GetWindow(this) as MainWindow)?.Store;

    private string FileFilter => Loc.T("settings.general.transfer.filter") + "|*.json";

    private void Export_Click(object sender, RoutedEventArgs e)
    {
        if (Store is not { } store) return;
        var dialog = new SaveFileDialog
        {
            Filter = FileFilter,
            FileName = Loc.T("settings.general.transfer.fileName") + ".json",
            DefaultExt = ".json",
        };
        if (dialog.ShowDialog(Window.GetWindow(this)) != true) return;
        try
        {
            File.WriteAllText(dialog.FileName, store.Export());
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            Say(Loc.F("settings.general.transfer.failed", ex.Message), MessageBoxImage.Warning);
        }
    }

    private void Import_Click(object sender, RoutedEventArgs e)
    {
        if (Store is not { } store) return;
        var dialog = new OpenFileDialog { Filter = FileFilter };
        if (dialog.ShowDialog(Window.GetWindow(this)) != true) return;
        try
        {
            // A settings file is a few kilobytes: anything big is something else.
            if (new FileInfo(dialog.FileName).Length > SettingsDocument.MaxBytes ||
                SettingsDocument.Read(dialog.FileName) is not { } imported ||
                store.PreviewImport(imported.ToJsonString()) is not { } pages)
            {
                Say(Loc.T("settings.general.transfer.notSettings"), MessageBoxImage.Warning);
                return;
            }
            if (pages.Length == 0)
            {
                Say(Loc.T("settings.general.transfer.same"), MessageBoxImage.Information);
                return;
            }
            string summary = string.Join(Environment.NewLine, pages.Select(p => "• " + Loc.T("settings.nav." + p)));
            if (Say(Loc.T("settings.general.transfer.confirm") + Environment.NewLine + Environment.NewLine + summary,
                    MessageBoxImage.Question, MessageBoxButton.YesNo) != MessageBoxResult.Yes) return;
            if (!store.Import(imported.ToJsonString()))
            {
                Say(Loc.T("settings.general.transfer.notSettings"), MessageBoxImage.Warning);
                return;
            }
            Say(Loc.T("settings.general.transfer.imported"), MessageBoxImage.Information);
        }
        catch (InvalidDataException)
        {
            Say(Loc.T("settings.general.transfer.notSettings"), MessageBoxImage.Warning);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            Say(Loc.F("settings.general.transfer.failed", ex.Message), MessageBoxImage.Warning);
        }
    }

    private void Reset_Click(object sender, RoutedEventArgs e)
    {
        if (Store is not { } store) return;
        if (Say(Loc.T("settings.general.reset.confirm"), MessageBoxImage.Warning, MessageBoxButton.YesNo) !=
            MessageBoxResult.Yes)
        {
            return;
        }
        try
        {
            store.RestoreDefaults();
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            Say(Loc.F("settings.general.transfer.failed", ex.Message), MessageBoxImage.Warning);
        }
    }

    private MessageBoxResult Say(string text, MessageBoxImage image, MessageBoxButton buttons = MessageBoxButton.OK) =>
        MessageBox.Show(Window.GetWindow(this), text, Project.Name, buttons, image,
                        buttons == MessageBoxButton.YesNo ? MessageBoxResult.No : MessageBoxResult.OK,
                        Loc.IsRightToLeft ? MessageBoxOptions.RtlReading | MessageBoxOptions.RightAlign
                                          : MessageBoxOptions.None);

    // The release notes in the update sheet; the release page when MacWin has none.
    private void WhatsNew_Click(object sender, RoutedEventArgs e)
    {
        if (!string.IsNullOrEmpty(_update.Notes) && Window.GetWindow(this) is MainWindow window) window.ShowUpdate(_update);
        else HostControl.OpenUrl(_update.NotesUrl ?? Project.ReleasesUrl);
    }
}
