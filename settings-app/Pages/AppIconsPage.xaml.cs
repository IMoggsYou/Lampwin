// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Collections.ObjectModel;
using System.ComponentModel;
using System.IO;
using System.Runtime.CompilerServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using Microsoft.Win32;

namespace MacWin.Settings.Pages;

/// <summary>A program in a row's list: none, one on this PC, or "Other program…".</summary>
public sealed record ProgramOption(string? Exe, string Label, bool IsOther = false);

internal sealed record IconReviewItem(string Name, string Before, string After, ImageSource? PreviousImage, ImageSource? NextImage)
{
    public string Description => $"{Name}    {Before} → {After}";
    public override string ToString() => Description;
}

/// <summary>One library icon and the program it is given to.</summary>
public sealed class IconRow : INotifyPropertyChanged
{
    public event PropertyChangedEventHandler? PropertyChanged;
    internal Action<IconRow, ProgramOption?, ProgramOption?>? SelectionChanged;

    public required LibraryIcon Icon { get; init; }
    public string Name => Icon.Name;
    public required List<ProgramOption> Options { get; set; }

    private ImageSource? _preview;
    /// <summary>Decoded in the background: the list shows at once, however long it is.</summary>
    public ImageSource? Preview
    {
        get => _preview;
        set
        {
            _preview = value;
            Raise();
        }
    }

    private ProgramOption? _selected;
    public ProgramOption? Selected
    {
        get => _selected;
        set
        {
            if (Equals(_selected, value)) return;
            var old = _selected;
            _selected = value;
            Raise();
            Raise(nameof(Status));
            SelectionChanged?.Invoke(this, old, value);
        }
    }

    /// <summary>Sets the selection without acting on it (the page's own updates).</summary>
    internal void Show(ProgramOption? option)
    {
        _selected = option;
        Raise(nameof(Selected));
        Raise(nameof(Status));
    }

    public string Status => _selected?.Exe is string exe ? exe : Loc.T("settings.icons.status.free");

    private void Raise([CallerMemberName] string? name = null) =>
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
}

/// <summary>
/// App icons: the icons the user added (and those that come with MacWin), each given to a
/// program - or to none, which keeps the icon in the library. The work happens in
/// AppIconActions, off the UI thread.
/// </summary>
public partial class AppIconsPage : UserControl
{
    private readonly ObservableCollection<IconRow> _rows = new();
    private SettingsModel? _model;
    private List<KnownProgram> _programs = [];
    private bool _busy;
    private TaskCompletionSource<bool>? _review;
    private int _previewGeneration;

    public AppIconsPage()
    {
        InitializeComponent();
        Rows.ItemsSource = _rows;
        Loaded += async (_, _) => await OnLoadedAsync();
        Unloaded += (_, _) =>
        {
            _review?.TrySetResult(false);
            _previewGeneration++;
            if (_model is not null) _model.PropertyChanged -= Model_PropertyChanged;
            AppIconActions.Changed -= OnActionsChanged;
            _model = null;
        };
    }

    private async Task OnLoadedAsync()
    {
        if (App.Snapshot)
        {
            EmptyText.Visibility = Visibility.Visible;
            return;
        }
        _model = DataContext as SettingsModel;
        if (_model is null) return;
        _model.PropertyChanged += Model_PropertyChanged;
        AppIconActions.Changed += OnActionsChanged;
        Rebuild();   // the library right away, the programs' names when they are found
        try
        {
            _programs = await AppIconActions.ProgramsAsync();
            Rebuild();
            // An update of a program may have put back its shortcuts with the old icon.
            await AppIconActions.Exclusive(async () =>
            {
                var choices = _model?.AppIcons == true ? _model.AppIconChoices.ToList() : [];
                if (choices.Count > 0 && await AppIconActions.Sta(() => ApplyShortcuts(choices)) > 0)
                    TaskbarBar.Visibility = Visibility.Visible;
                return true;
            });
        }
        catch (Exception ex)
        {
            App.Report(ex);
        }
    }

    private void OnActionsChanged() => Dispatcher.BeginInvoke(Rebuild);

    private static int ApplyShortcuts(List<AppIconChoice> choices) =>
        choices.Where(c => File.Exists(AppIconStore.AppIconPath(c.Program)))
               .Sum(c => AppIconStore.SetShortcuts(c.Program, AppIconStore.AppIconPath(c.Program)));

    private async void Model_PropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        // Turned off: the shortcuts get their own icons back (the windows theirs from MacWin).
        if (e.PropertyName != nameof(SettingsModel.AppIcons) || _model is null || _model.SuppressSideEffects) return;
        bool on = _model.AppIcons;
        var choices = _model.AppIconChoices.ToList();
        try
        {
            await AppIconActions.Sta(() =>
            {
                if (on) return ApplyShortcuts(choices);
                foreach (var c in choices) AppIconStore.RestoreShortcuts(c.Program);
                return 0;
            });
            TaskbarBar.Visibility = Visibility.Visible;
        }
        catch (Exception ex)
        {
            App.Report(ex);
        }
    }

    // ---- rows --------------------------------------------------------------------------

    private void Rebuild()
    {
        if (_model is null) return;
        var library = AppIconStore.Library();
        var options = new List<ProgramOption> { new(null, Loc.T("settings.icons.program.none")) };
        options.AddRange(_programs.Select(p => new ProgramOption(p.Exe, Label(p))));
        // A program given an icon earlier but not found now (uninstalled, never opened).
        foreach (var c in _model.AppIconChoices)
            if (!options.Any(o => o.Exe == c.Program)) options.Add(new ProgramOption(c.Program, c.Program));
        options.Add(new ProgramOption(null, Loc.T("settings.icons.program.other"), IsOther: true));

        var previews = _rows.ToDictionary(r => r.Icon.Id, r => r.Preview, StringComparer.OrdinalIgnoreCase);
        _rows.Clear();
        foreach (var icon in library)
        {
            var row = new IconRow { Icon = icon, Options = options };
            if (previews.TryGetValue(icon.Id, out var preview)) row.Preview = preview;
            var choice = _model.AppIconChoices.FirstOrDefault(c => c.IconId == icon.Id);
            row.Show(choice is null ? options[0] : options.First(o => o.Exe == choice.Program));
            row.SelectionChanged = OnSelectionChanged;
            _rows.Add(row);
        }
        EmptyText.Visibility = _rows.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        _ = LoadPreviewsAsync(_rows.Where(r => r.Preview is null).ToList(), ++_previewGeneration);
    }

    private async Task LoadPreviewsAsync(List<IconRow> rows, int generation)
    {
        // Display the visible rows before decoding the rest of a large library.
        foreach (var group in rows.Chunk(24))
        {
            var images = await AppIconActions.Sta(() => group.Select(r => LoadPreview(r.Icon.PreviewPath)).ToArray());
            if (generation != _previewGeneration) return;
            for (int i = 0; i < group.Length; i++) group[i].Preview = images[i];
        }
    }

    private static string Label(KnownProgram p) =>
        string.Equals(Path.GetFileNameWithoutExtension(p.Exe), p.Name, StringComparison.OrdinalIgnoreCase)
            ? p.Exe
            : $"{p.Name} ({p.Exe})";

    private static ImageSource? LoadPreview(string path)
    {
        try
        {
            var image = new BitmapImage();
            image.BeginInit();
            image.UriSource = new Uri(path);
            image.CacheOption = BitmapCacheOption.OnLoad;                 // the file stays free
            image.CreateOptions = BitmapCreateOptions.IgnoreImageCache;   // a re-imported icon shows
            image.DecodePixelWidth = 80;
            image.EndInit();
            image.Freeze();
            return image;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or NotSupportedException or UriFormatException
                                        or FileFormatException or ArgumentException or System.Runtime.InteropServices.COMException)
        {
            return null;
        }
    }

    private async void OnSelectionChanged(IconRow row, ProgramOption? old, ProgramOption? chosen)
    {
        if (_model is null) return;
        if (chosen?.IsOther == true)
        {
            var dialog = new OpenFileDialog { Filter = $"{Loc.T("settings.icons.exeFilter")}|*.exe" };
            if (dialog.ShowDialog(Window.GetWindow(this)) != true)
            {
                row.Show(old);
                return;
            }
            string exe = Path.GetFileName(dialog.FileName).ToLowerInvariant();
            chosen = row.Options.FirstOrDefault(o => o.Exe == exe);
            if (chosen is null)
            {
                chosen = new ProgramOption(exe, exe);
                row.Options.Insert(row.Options.Count - 1, chosen);
            }
            row.Show(chosen);
        }
        await Work(async model =>
        {
            await AppIconActions.GiveAsync(model, row.Icon, chosen?.Exe);
            return true;
        });
    }

    private async void Remove_Click(object sender, RoutedEventArgs e)
    {
        if ((sender as FrameworkElement)?.DataContext is not IconRow row) return;
        await Work(async model =>
        {
            bool assigned = row.Selected?.Exe is not null;
            await AppIconActions.GiveAsync(model, row.Icon, null);
            AppIconStore.Delete(row.Icon);
            return assigned;
        });
    }

    // ---- import ------------------------------------------------------------------------

    private async void ImportFiles_Click(object sender, RoutedEventArgs e)
    {
        string patterns = string.Join(";", IconImport.Extensions.Select(x => "*" + x));
        var dialog = new OpenFileDialog { Multiselect = true, Filter = $"{Loc.T("settings.icons.iconFilter")}|{patterns}" };
        if (dialog.ShowDialog(Window.GetWindow(this)) == true) await ImportAsync(dialog.FileNames);
    }

    private async void ImportFolder_Click(object sender, RoutedEventArgs e)
    {
        var dialog = new OpenFolderDialog();
        if (dialog.ShowDialog(Window.GetWindow(this)) != true) return;
        await ImportAsync(await ExpandAsync([dialog.FolderName]));
    }

    /// <summary>The icon files among `paths`, folders searched through (on a worker thread:
    /// a big folder takes a moment).</summary>
    private static Task<List<string>> ExpandAsync(IReadOnlyList<string> paths)
    {
        var options = new EnumerationOptions { RecurseSubdirectories = true, IgnoreInaccessible = true };
        return AppIconActions.Sta(() => paths
            .SelectMany(p => Directory.Exists(p) ? Directory.EnumerateFiles(p, "*", options) : [p])
            .Where(IconImport.IsSupported)
            .Distinct(StringComparer.OrdinalIgnoreCase)
            .ToList());
    }

    // ---- drag and drop -------------------------------------------------------------------
    // Icon files and folders dropped anywhere on the page are added like "Choose files…";
    // a dropped icon set is loaded.

    private static string[] Dropped(DragEventArgs e) =>
        e.Data.GetDataPresent(DataFormats.FileDrop) && e.Data.GetData(DataFormats.FileDrop) is string[] paths ? paths : [];

    private static bool IsSet(string path) =>
        string.Equals(Path.GetExtension(path), AppIconStore.SetExtension, StringComparison.OrdinalIgnoreCase);

    private static bool Usable(string path) => Directory.Exists(path) || IconImport.IsSupported(path) || IsSet(path);

    private void Page_DragOver(object sender, DragEventArgs e)
    {
        bool ok = !_busy && _model is not null && Dropped(e).Any(Usable);
        e.Effects = ok ? DragDropEffects.Copy : DragDropEffects.None;
        DropHint.Visibility = ok ? Visibility.Visible : Visibility.Collapsed;
        e.Handled = true;
    }

    private void Page_DragLeave(object sender, DragEventArgs e) => DropHint.Visibility = Visibility.Collapsed;

    private async void Page_Drop(object sender, DragEventArgs e)
    {
        DropHint.Visibility = Visibility.Collapsed;
        var paths = Dropped(e);
        e.Handled = true;
        if (_busy || _model is null || paths.Length == 0) return;
        if (paths.FirstOrDefault(IsSet) is string set)
        {
            await LoadSetAsync(set);
            return;
        }
        await ImportAsync(await ExpandAsync(paths));
    }

    private Task ImportAsync(IReadOnlyList<string> files) => files.Count == 0 ? Task.CompletedTask : Work(async model =>
    {
        var progress = new Progress<(int Done, int Total)>(p =>
            ImportRow.Description = Loc.F("settings.icons.import.busy", p.Done, p.Total));
        var (added, failed) = await AppIconActions.ImportAsync(files, progress);
        int given = await AppIconActions.AutoGiveAsync(model, added);
        string done = Loc.F("settings.icons.import.done", added.Count, given);
        if (failed.Count > 0) done += " " + Loc.F("settings.icons.import.failed", failed.Count);
        Skipped.ItemsSource = failed.Select(f => Path.GetFileName(f.File) + "  ·  " +
            Loc.T("settings.icons.skip." + f.Reason)).ToArray();
        Skipped.Visibility = failed.Count == 0 ? Visibility.Collapsed : Visibility.Visible;
        _rows.Clear(); // An existing name can now have different pixels.
        ImportRow.Description = done;
        return given > 0;
    });

    /// <summary>One change at a time: the buttons wait, the list is rebuilt afterwards, and
    /// the taskbar bar shows when `work` changed what programs show.</summary>
    private async Task Work(Func<SettingsModel, Task<bool>> work)
    {
        if (_busy || _model is null) return;
        var model = _model;
        _busy = true;
        Button[] buttons = [ImportFilesButton, ImportFolderButton, SaveSetButton, LoadSetButton, MatchButton, WindowsButton, RemoveAllButton];
        Rows.IsEnabled = EnableIcons.IsEnabled = false;
        foreach (var b in buttons) b.IsEnabled = false;
        try
        {
            if (await AppIconActions.Exclusive(() => work(model)) && model.AppIcons) TaskbarBar.Visibility = Visibility.Visible;
        }
        catch (Exception ex)
        {
            App.Report(ex);
        }
        finally
        {
            _busy = false;
            Rows.IsEnabled = EnableIcons.IsEnabled = true;
            foreach (var b in buttons) b.IsEnabled = true;
            Rebuild();
        }
    }

    // ---- sets and reset ----------------------------------------------------------------

    private string SetFilter => $"{Loc.T("settings.icons.sets.filter")}|*{AppIconStore.SetExtension}";

    private async void SaveSet_Click(object sender, RoutedEventArgs e)
    {
        var dialog = new SaveFileDialog
        {
            Filter = SetFilter,
            FileName = Project.Name + AppIconStore.SetExtension,
            DefaultExt = AppIconStore.SetExtension,
        };
        if (dialog.ShowDialog(Window.GetWindow(this)) != true) return;
        await Work(async model =>
        {
            await AppIconActions.SaveSetAsync(model, dialog.FileName);
            SetsRow.Description = Loc.F("settings.icons.sets.saved", Path.GetFileName(dialog.FileName));
            return false;
        });
    }

    private async void LoadSet_Click(object sender, RoutedEventArgs e)
    {
        var dialog = new OpenFileDialog { Filter = SetFilter };
        if (dialog.ShowDialog(Window.GetWindow(this)) == true) await LoadSetAsync(dialog.FileName);
    }

    private static Dictionary<string, ImageSource?> ReadPreviews(IEnumerable<string> names, string folder) =>
        names.Where(id => id.Length > 0 && id.IndexOfAny(Path.GetInvalidFileNameChars()) < 0)
             .Distinct(StringComparer.OrdinalIgnoreCase)
             .ToDictionary(id => id, id => LoadPreview(Path.Combine(folder, id + ".png")), StringComparer.OrdinalIgnoreCase);

    internal void PresentChanges(IReadOnlyList<IconChange> changes, string[] replaced,
        Dictionary<string, ImageSource?> previous, Dictionary<string, ImageSource?> next)
    {
        string fallback = Loc.T("settings.animations.effect.windows");
        ChangeSummary.Text = Loc.F("settings.icons.sets.summary", changes.Count, replaced.Length);
        IconReviewItem Row(string name, string? before, string? after) => new(name, before ?? fallback, after ?? fallback,
            previous.GetValueOrDefault(before ?? ""), next.GetValueOrDefault(after ?? ""));
        Changes.ItemsSource = changes.Select(c => Row(c.Program, c.Before, c.After))
            .Concat(replaced.Select(id => Row(Loc.F("settings.icons.sets.replace", id), id, id))).ToArray();
        SetReview.Visibility = Visibility.Visible;
        SetReview.BringIntoView();
        if (!App.Snapshot) CancelSet.Focus();
    }

    private void ApplyReview_Click(object sender, RoutedEventArgs e) => _review?.TrySetResult(true);
    private void CancelReview_Click(object sender, RoutedEventArgs e) => _review?.TrySetResult(false);

    private void Review_KeyDown(object sender, System.Windows.Input.KeyEventArgs e)
    {
        if (e.Key != System.Windows.Input.Key.Escape) return;
        _review?.TrySetResult(false);
        e.Handled = true;
    }

    private async Task LoadSetAsync(string path)
    {
        if (App.Snapshot || Window.GetWindow(this) is not MainWindow owner) return;
        await Work(async model =>
        {
            var previous = model.AppIconChoices.ToArray();
            bool enabled = model.AppIcons;
            bool preparing = true;
            bool applying = false;
            string description = Loc.T("settings.icons.sets.description");
            var progress = new Progress<(int Done, int Total)>(p =>
            {
                if (preparing) SetsRow.Description = Loc.F("settings.icons.import.busy", p.Done, p.Total);
            });
            try
            {
                var old = previous.ToDictionary(c => c.Program, c => c.IconId, StringComparer.OrdinalIgnoreCase);
                using var plan = await AppIconActions.Sta(() =>
                    IconSetPlan.Prepare(path, old, AppIconStore.LibraryDir, progress));
                preparing = false;
                if (!IsLoaded || _model != model) return false;
                _review = new(TaskCreationOptions.RunContinuationsAsynchronously);
                SetsRow.Description = Path.GetFileName(path);
                var previews = await AppIconActions.Sta(() => (
                    Before: ReadPreviews(old.Values.Concat(plan.Replaced), AppIconStore.LibraryDir),
                    After: ReadPreviews(plan.Apps.Values.Concat(plan.Replaced), plan.PreviewFolder)));
                if (_model != model || !IsLoaded) return false;
                PresentChanges(plan.Changes, plan.Replaced, previews.Before, previews.After);
                if (!await _review.Task || !IsLoaded || _model != model)
                {
                    SetsRow.Description = description;
                    return false;
                }
                SetReview.Visibility = Visibility.Collapsed;
                bool Current() => enabled == model.AppIcons && previous.SequenceEqual(model.AppIconChoices);
                if (!Current() || !owner.Store.Flush() || !Current())
                {
                    SetsRow.Description = Loc.T("settings.icons.sets.aborted");
                    return false;
                }
                applying = owner.WritingIconSet = true;
                SetsRow.Description = Loc.T("settings.general.status.busy");
                await AppIconActions.Sta(() =>
                {
                    AppIconStore.ApplySet(plan, enabled, () => Dispatcher.Invoke(() =>
                        Current() && owner.Store.TrySaveIcons(plan.Apps)));
                    return true;
                });
                _rows.Clear();
                SetsRow.Description = Loc.F("settings.icons.sets.loaded", plan.Apps.Count);
                return true;
            }
            catch (Exception ex) when (ex is InvalidDataException or System.Text.Json.JsonException or IOException
                                        or UnauthorizedAccessException or NotSupportedException or ArgumentException
                                        or FileFormatException or InvalidOperationException or OverflowException
                                        or System.Runtime.InteropServices.COMException)
            {
                App.Log($"Icons: {ex}");
                SetsRow.Description = Loc.T(ex is IconRecoveryException ? "settings.icons.sets.recovery" :
                    applying ? "settings.icons.sets.aborted" : "settings.icons.sets.invalid");
                return false;
            }
            finally
            {
                if (applying) owner.WritingIconSet = false;
                preparing = false;
                SetReview.Visibility = Visibility.Collapsed;
                Changes.ItemsSource = null;
                _review = null;
            }
        });
        if (IsLoaded && Window.GetWindow(this)?.IsActive == true) LoadSetButton.Focus();
    }

    private async void Match_Click(object sender, RoutedEventArgs e) => await Work(async model =>
    {
        int given = await AppIconActions.MatchAllAsync(model);
        _programs = await AppIconActions.ProgramsAsync();
        MatchRow.Description = Loc.F("settings.icons.match.done", given);
        return given > 0;
    });

    private async void WindowsIcons_Click(object sender, RoutedEventArgs e) => await Work(async model =>
    {
        await AppIconActions.UseWindowsIconsAsync(model);
        WindowsRow.Description = Loc.T("settings.icons.windows.done");
        return true;
    });

    private async void RemoveAll_Click(object sender, RoutedEventArgs e)
    {
        int count = _rows.Count;
        if (count == 0) return;
        var answer = MessageBox.Show(Window.GetWindow(this), Loc.F("settings.icons.removeAll.confirm", count), Project.Name,
                                     MessageBoxButton.YesNo, MessageBoxImage.Warning, MessageBoxResult.No,
                                     Loc.IsRightToLeft ? MessageBoxOptions.RtlReading | MessageBoxOptions.RightAlign
                                                       : MessageBoxOptions.None);
        if (answer != MessageBoxResult.Yes) return;
        await Work(async model =>
        {
            await AppIconActions.RemoveAllAsync(model);
            _rows.Clear();   // the old previews go with them
            return true;
        });
    }

    private async void Refresh_Click(object sender, RoutedEventArgs e)
    {
        if (App.Snapshot || MessageBox.Show(Window.GetWindow(this), Loc.T("settings.shell.confirmRestart"), Project.Name,
                MessageBoxButton.YesNo, MessageBoxImage.Question, MessageBoxResult.No,
                Loc.IsRightToLeft ? MessageBoxOptions.RtlReading | MessageBoxOptions.RightAlign : MessageBoxOptions.None)
            != MessageBoxResult.Yes) return;
        var button = (Button)sender;
        button.IsEnabled = false;
        try
        {
            if (await Task.Run(Native.RestartShellAsync)) TaskbarBar.Visibility = Visibility.Collapsed;
            else MessageBox.Show(Window.GetWindow(this), Loc.T("settings.shell.restartFailed"), Project.Name,
                                 MessageBoxButton.OK, MessageBoxImage.Warning);
        }
        finally { button.IsEnabled = true; }
    }
}
