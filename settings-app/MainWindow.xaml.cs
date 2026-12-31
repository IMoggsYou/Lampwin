// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.ComponentModel;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using System.Windows.Threading;
using MacWin.Settings.Controls;
using MacWin.Settings.Pages;

namespace MacWin.Settings;

public sealed class NavItem
{
    /// <summary>Stable name for "--page" (titles are translated).</summary>
    public required string Id { get; init; }
    public string TitleKey => "settings.nav." + Id;
    public required Brush Tint { get; init; }
    /// <summary>Lampwin's vector artwork on a 24 x 24 grid (Theme/Icons.xaml).</summary>
    public required Drawing Icon { get; init; }
    public required Func<UserControl> Create { get; init; }

    public string Title => Loc.T(TitleKey);

    public string Group => Loc.T(Id switch
    {
        "animations" or "corners" => "settings.nav.windowsGroup",
        "widgets" or "island" or "desktop" or "icons" => "settings.nav.personalGroup",
        _ => "settings.nav.systemGroup",
    });
}

public partial class MainWindow : Window
{
    private readonly SettingsStore _store = new();
    /// <summary>For the pages that work on the file itself (General → Your settings).</summary>
    internal SettingsStore Store => _store;
    internal bool WritingIconSet { get; set; }
    private readonly List<NavItem> _items;
    private readonly Dictionary<NavItem, UserControl> _pages = new();
    private readonly ICollectionView _view;
    private SettingsSearch? _index;
    private IInputElement? _previousFocus;
    private readonly DispatcherTimer _statusPoll = new() { Interval = TimeSpan.FromSeconds(1.5) };
    private readonly string? _snapshotDir;
    private readonly WindowShadow _shadow;
    private DateTime _updateStamp;
    private bool _updateOffered;   // once per window: "Not now" means until it opens again

    public MainWindow(string? snapshotDir, string? startPage)
    {
        InitializeComponent();
        _snapshotDir = snapshotDir;
        _store.Load();
        DataContext = _store.Model;
        if (!App.Snapshot) _ = _store.Model.RefreshAutostartAsync();

        _items = new List<NavItem>
        {
            new()
            {
                Id = "animations",
                Tint = Gradient("#FF4A9DFF", "#FF6132E6"), Create = () => new AnimationsPage(),
                Icon = IconShape("Icon.Animations"),
            },
            new()
            {
                Id = "corners",
                Tint = Gradient("#FF42D787", "#FF00964F"), Create = () => new CornersPage(),
                Icon = IconShape("Icon.Corners"),
            },
            new()
            {
                Id = "widgets",
                Tint = Gradient("#FF32C8F6", "#FF0065E8"), Create = () => new WidgetsPage(),
                Icon = IconShape("Icon.Widgets"),
            },
            new()
            {
                Id = "island",
                Tint = Gradient("#FF6357A5", "#FF161526"), Create = () => new IslandPage(),
                Icon = IconShape("Icon.Island"),
            },
            new()
            {
                Id = "desktop",
                Tint = Gradient("#FF54C7FF", "#FF3254D9"), Create = () => new DesktopPage(),
                Icon = IconShape("Icon.Desktop"),
            },
            new()
            {
                Id = "icons",
                Tint = Gradient("#FFFFB538", "#FFF14A20"), Create = () => new AppIconsPage(),
                Icon = IconShape("Icon.AppIcons"),
            },
            new()
            {
                Id = "general",
                Tint = Gradient("#FF9DAFC4", "#FF4C576D"), Create = () => new GeneralPage(),
                Icon = IconShape("Icon.General"),
            },
            new()
            {
                Id = "exclusions",
                Tint = Gradient("#FFFF7367", "#FFDB1832"), Create = () => new ExclusionsPage(),
                Icon = IconShape("Icon.Exclusions"),
            },
            new()
            {
                Id = "privacy",
                Tint = Gradient("#FF417AF2", "#FF1836B0"), Create = () => new PrivacyPage(),
                Icon = IconShape("Icon.Privacy"),
            },
            new()
            {
                Id = "tweaks",
                Tint = Gradient("#FF0AC9C2", "#FF007994"), Create = () => new PrivacyPage(SwitchSet.Tweaks),
                Icon = IconShape("Icon.Tweaks"),
            },
            new()
            {
                Id = "about",
                Tint = Gradient("#FFAA83FF", "#FF5838CC"), Create = () => new AboutPage(),
                Icon = IconShape("Icon.About"),
            },
        };
        _view = CollectionViewSource.GetDefaultView(_items);
        _view.GroupDescriptions.Add(new PropertyGroupDescription(nameof(NavItem.Group)));
        Nav.ItemsSource = _view;
        Nav.SizeChanged += (_, e) =>
        {
            if (e.HeightChanged) RevealSelection();
        };
        PreviewKeyDown += (_, e) =>
        {
            if (e.Key != Key.F || Keyboard.Modifiers != ModifierKeys.Control ||
                WelcomeSheet.IsOpen || UpdateSheet.IsOpen) return;
            if (!Search.IsKeyboardFocused) _previousFocus = Keyboard.FocusedElement;
            Search.Focus();
            Search.SelectAll();
            e.Handled = true;
        };
        ApplyLanguage();   // before a page exists: nothing to rebuild yet
        int start = PageIndex(startPage);
        Nav.SelectedIndex = start >= 0 ? start : 0;

        Loc.Changed += ApplyLanguage;
        Closed += (_, _) => Loc.Changed -= ApplyLanguage;
        _store.Model.PropertyChanged += (_, e) =>
        {
            // After the click that changed it has finished: the page holding the list is rebuilt.
            if (e.PropertyName == nameof(SettingsModel.Language))
                Dispatcher.BeginInvoke(DispatcherPriority.Background, () => Loc.Apply(_store.Model.Language));
        };

        // This window has the corners it sets (it draws them itself, see UpdateShape).
        _shadow = new WindowShadow(this, CornerRadius, CornerSmoothing);
        Outline.Visibility = _store.Model.WindowBorders ? Visibility.Visible : Visibility.Collapsed;
        _store.Model.PropertyChanged += (_, e) =>
        {
            // Window borders off: this window has no outline either, like every other one.
            if (e.PropertyName == nameof(SettingsModel.WindowBorders))
                Outline.Visibility = _store.Model.WindowBorders ? Visibility.Visible : Visibility.Collapsed;
            if (e.PropertyName is not (nameof(SettingsModel.CornerRadius) or nameof(SettingsModel.CornerSmoothing))) return;
            UpdateShape();
            _shadow.SetCorners(CornerRadius, CornerSmoothing);
        };
        SourceInitialized += (_, _) =>
        {
            Native.ApplyWindowAttributes(this, Theme.IsDark);
            HwndSource.FromHwnd(new WindowInteropHelper(this).Handle)?.AddHook(WndProc);
        };
        Theme.Changed += () => Native.ApplyWindowAttributes(this, Theme.IsDark);
        StateChanged += (_, _) =>
        {
            UpdateShape();
            _shadow.UpdateVisibility();
        };
        Loaded += (_, _) =>
        {
            PlayOpenAnimation();
            if (_snapshotDir is null) _shadow.Attach(TimeSpan.FromMilliseconds(200));
        };
        Closed += (_, _) => _shadow.Close();
        ContentRendered += (_, _) =>
        {
            if (_snapshotDir is not null)
            {
                _ = RunSnapshotsChecked(_snapshotDir);
                return;
            }
            if (_store.WelcomePending) WelcomeSheet.Show();
            else OfferUpdate();
            // Icons that came with MacWin (or with an update of it) go to their programs.
            _ = AppIconActions.EnsureBundledAsync(_store.Model);
        };
        UpdateSheet.Finished += install =>
        {
            if (UpdateSheet.DontShowAgain) _store.Model.UpdatePrompt = false;
            if (!install || App.Snapshot) return;
            // The General page shows the download and the installation.
            Search.Clear();
            Nav.SelectedIndex = PageIndex("general");
            if (PageHost.Content is GeneralPage general) general.RequestUpdate(true);
        };
        WelcomeSheet.TrySave = _store.TryFinishWelcome;
        WelcomeSheet.Finished += OfferUpdate;
        _store.SaveFailed += () =>
            MessageBox.Show(this, Loc.T("settings.error.unsaved"), Project.Name, MessageBoxButton.OK,
                            MessageBoxImage.Warning, MessageBoxResult.OK,
                            Loc.IsRightToLeft ? MessageBoxOptions.RtlReading | MessageBoxOptions.RightAlign : MessageBoxOptions.None);
        Closing += (_, e) =>
        {
            if (e.Cancel || App.Snapshot) return;
            if (WritingIconSet)
            {
                e.Cancel = true;
                return;
            }
            var windows = _pages.Values.OfType<PrivacyPage>();
            if (windows.Any(p => p.Applying))
            {
                e.Cancel = true;
                Nav.SelectedItem = _pages.First(p => p.Value is PrivacyPage { Applying: true }).Key;
                return;
            }
            if (windows.Any(p => p.HasPending) &&
                MessageBox.Show(this, Loc.T("settings.privacy.leave"), Project.Name, MessageBoxButton.YesNo,
                                MessageBoxImage.Question, MessageBoxResult.No,
                                Loc.IsRightToLeft ? MessageBoxOptions.RtlReading | MessageBoxOptions.RightAlign : MessageBoxOptions.None)
                != MessageBoxResult.Yes)
            {
                e.Cancel = true;
                return;
            }
            if (_store.Flush()) return;
            e.Cancel = MessageBox.Show(this, Loc.T("settings.error.discard"), Project.Name, MessageBoxButton.YesNo,
                                       MessageBoxImage.Warning, MessageBoxResult.No,
                                       Loc.IsRightToLeft ? MessageBoxOptions.RtlReading | MessageBoxOptions.RightAlign : MessageBoxOptions.None)
                       != MessageBoxResult.Yes;
        };

        _statusPoll.Tick += (_, _) => UpdateStatus();
        if (!App.Snapshot) _statusPoll.Start();
        UpdateStatus();
    }

    internal static string[] PageIds => SettingsSearch.Pages;

    /// <summary>Index of a page by its id ("general") or its title in any language.</summary>
    public int PageIndex(string? page)
    {
        if (string.IsNullOrEmpty(page)) return -1;
        return _items.FindIndex(i => string.Equals(i.Id, page, StringComparison.OrdinalIgnoreCase) ||
                                     string.Equals(i.Title, page, StringComparison.OrdinalIgnoreCase));
    }

    private static readonly uint ShowMessage = Native.RegisterWindowMessage(Native.ShowMessage);

    private IntPtr WndProc(IntPtr hwnd, int msg, IntPtr wParam, IntPtr lParam, ref bool handled)
    {
        const int WM_WINDOWPOSCHANGED = 0x0047, WM_GETMINMAXINFO = 0x0024;
        if (msg == WM_GETMINMAXINFO) Native.FitMaximizedToWorkArea(hwnd, lParam);   // WPF still adds the min size
        else if (msg == WM_WINDOWPOSCHANGED) _shadow.Sync();   // moved, resized or z-order changed
        else if ((uint)msg == ShowMessage)
        {
            // Another copy was started (Start menu, tray): it hands over to this window.
            int page = (int)wParam - 1;
            if (page >= 0 && page < PageIds.Length)
            {
                Search.Clear();
                Nav.SelectedItem = _items.First(i => i.Id == PageIds[page]);
            }
            Native.Activate(hwnd);
            handled = true;
        }
        return IntPtr.Zero;
    }

    // The language changed (or was set for the first time): every text, the reading
    // direction and the fonts follow. Pages are made again, so their texts are fresh.
    private void ApplyLanguage()
    {
        Title = BuildChannel.Caption(Loc.T("settings.window.title"));
        Frame.FlowDirection = Loc.FlowDirection;
        Language = Loc.XmlLanguage;
        // Western digits everywhere: with Arabic, WPF would treat them as Arabic numbers
        // and reorder "Windows 11" into "11 Windows".
        NumberSubstitution.SetCultureSource(this, NumberCultureSource.Override);
        NumberSubstitution.SetCultureOverride(this, System.Globalization.CultureInfo.GetCultureInfo("en-US"));
        NumberSubstitution.SetSubstitution(this, NumberSubstitutionMethod.European);
        Search.Tag = Loc.T("settings.search.placeholder");
        System.Windows.Automation.AutomationProperties.SetName(Search, (string)Search.Tag);
        NoResults.Text = Loc.T("settings.search.none");
        _index = null;
        if (Search.Text.Length > 0) RefreshResults();
        var current = Nav.SelectedItem as NavItem;
        _view.Refresh();
        foreach (var (item, page) in _pages.ToArray())
        {
            if (page is PrivacyPage windows) windows.RefreshLanguage();
            else _pages.Remove(item);
        }
        if (current is not null)
        {
            Nav.SelectedItem = null;
            Nav.SelectedItem = current;
        }
        UpdateStatus();
    }

    private double CornerRadius => _store.Model.CornerRadius;
    private double CornerSmoothing => _store.Model.CornerSmoothing / 100;

    private void Root_SizeChanged(object sender, SizeChangedEventArgs e) => UpdateShape();

    // The corners from the settings: clip the whole window (sidebar, content, outline) to
    // its shape. A maximized window fills the work area and is square, like on macOS.
    private void UpdateShape()
    {
        Geometry? shape = WindowState == WindowState.Maximized || Root.ActualWidth <= 0
            ? null
            : Squircle.Create(Root.ActualWidth, Root.ActualHeight, CornerRadius, CornerSmoothing);
        Root.Clip = shape;
        Outline.Data = shape;
    }

    private void UpdateStatus()
    {
        bool running = App.Snapshot || HostControl.IsRunning;
        StatusDot.SetResourceReference(Shape.FillProperty, running ? "Brush.Good" : "Brush.Bad");
        StatusText.Text = BuildChannel.Caption(Loc.T(running ? "settings.status.running" : "settings.status.stopped"));
        StatusPill.IsHitTestVisible = !running;
        StatusPill.IsTabStop = !running;
        if (PageHost.Content is GeneralPage general) general.RefreshStatus();
        if (IsLoaded && !_store.WelcomePending) OfferUpdate();
    }

    // Without automatic installs, a version MacWin found is offered here: when the window
    // opens, or when it is found while the window is open.
    private void OfferUpdate()
    {
        var m = _store.Model;
        if (_updateOffered || _snapshotDir is not null || WelcomeSheet.IsOpen || !m.UpdateCheck || m.UpdateAutoInstall || !m.UpdatePrompt ||
            !HostControl.IsRunning)
            return;
        DateTime stamp;
        try
        {
            stamp = File.GetLastWriteTimeUtc(UpdateClient.StatePath);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return;
        }
        if (stamp == _updateStamp) return;
        _updateStamp = stamp;
        var update = UpdateClient.Read();
        if (update.Status != "available" || string.IsNullOrEmpty(update.Latest)) return;
        _updateOffered = true;
        UpdateSheet.Show(update);
    }

    /// <summary>The update sheet on request (General page, "What's new").</summary>
    internal void ShowUpdate(UpdateState update)
    {
        _updateOffered = true;
        if (!UpdateSheet.IsOpen) UpdateSheet.Show(update);
    }

    private async void StatusPill_Click(object sender, RoutedEventArgs e)
    {
        if (App.Snapshot || HostControl.IsRunning) return;
        StatusPill.IsEnabled = false;
        bool started = await HostControl.EnsureRunningAsync();
        StatusPill.IsEnabled = true;
        UpdateStatus();
        if (!started && IsVisible) ShowOperationFailure();
    }

    internal void ShowOperationFailure() =>
        MessageBox.Show(this, Loc.T("settings.general.operationFailed"), Project.Name, MessageBoxButton.OK,
                        MessageBoxImage.Warning, MessageBoxResult.OK,
                        Loc.IsRightToLeft ? MessageBoxOptions.RtlReading | MessageBoxOptions.RightAlign : MessageBoxOptions.None);

    // macOS-like appearance: a quick fade with a slight zoom.
    private void PlayOpenAnimation()
    {
        if (!Motion.On) return;
        var ease = new QuinticEase { EasingMode = EasingMode.EaseOut };
        Root.BeginAnimation(OpacityProperty, new ControlTransition(0, 1, TimeSpan.FromMilliseconds(200)));
        var zoom = new ControlTransition(0.965, 1, TimeSpan.FromMilliseconds(320)) { EasingFunction = ease };
        RootScale.BeginAnimation(ScaleTransform.ScaleXProperty, zoom);
        RootScale.BeginAnimation(ScaleTransform.ScaleYProperty, zoom);
    }

    // After grouping or resizing, the scroll viewer has its new viewport only after layout.
    private void RevealSelection()
    {
        Dispatcher.BeginInvoke(DispatcherPriority.Loaded, () =>
        {
            if (!Nav.IsVisible || Nav.SelectedItem is not NavItem selected) return;
            // Keep the first group heading with the first page when navigating back up.
            if (Nav.SelectedIndex == 0 && Elements(Nav).OfType<ScrollViewer>().FirstOrDefault() is { } list)
                list.ScrollToTop();
            else
                Nav.ScrollIntoView(selected);
        });
    }

    private void Nav_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (Nav.SelectedItem is not NavItem item) return;
        // A page request from the tray or another instance does not focus the list.
        RevealSelection();
        if (!_pages.TryGetValue(item, out var page))
        {
            page = item.Create();
            _pages[item] = page;
        }
        PageTitle.Text = item.Title;
        PageHost.Content = page;
        PendingHost.Content = (page as PrivacyPage)?.Actions;
        Scroller.ScrollToTop();

        // Continue from the visible position during rapid keyboard navigation.
        if (!Motion.On)
        {
            PageHost.BeginAnimation(OpacityProperty, null);
            PageShift.BeginAnimation(TranslateTransform.YProperty, null);
            return;
        }
        BounceIcon(item);
        var ease = new QuinticEase { EasingMode = EasingMode.EaseOut };
        bool interrupting = PageShift.Y > 0;
        double alpha = interrupting ? PageHost.Opacity : 0.72;
        double y = interrupting ? PageShift.Y : 6;
        PageHost.BeginAnimation(OpacityProperty, new ControlTransition
        {
            From = alpha, To = 1, Duration = TimeSpan.FromMilliseconds(140), FillBehavior = FillBehavior.Stop
        });
        PageShift.BeginAnimation(TranslateTransform.YProperty,
                                 new ControlTransition { From = y, To = 0, Duration = TimeSpan.FromMilliseconds(175),
                                                         EasingFunction = ease, FillBehavior = FillBehavior.Stop });
    }

    // The chosen page's icon gives a little bounce, like an icon tapped on iOS.
    private void BounceIcon(NavItem item)
    {
        if (Nav.ItemContainerGenerator.ContainerFromItem(item) is not ListBoxItem box) return;
        if (FindTile(box) is not { } tile) return;
        // A transform from the item template is shared and frozen: animate a copy of its own.
        if (tile.RenderTransform is not ScaleTransform { IsFrozen: false } scale)
        {
            scale = new ScaleTransform();
            tile.RenderTransform = scale;
        }
        var bounce = new ControlTransition
        {
            From = scale.ScaleX == 1 ? 0.92 : scale.ScaleX, To = 1,
            Duration = TimeSpan.FromMilliseconds(260), FillBehavior = FillBehavior.Stop,
            EasingFunction = new BackEase { EasingMode = EasingMode.EaseOut, Amplitude = 0.45 },
        };
        scale.BeginAnimation(ScaleTransform.ScaleXProperty, bounce);
        scale.BeginAnimation(ScaleTransform.ScaleYProperty, bounce);
    }

    private static FrameworkElement? FindTile(DependencyObject parent)
    {
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(parent); i++)
        {
            var child = VisualTreeHelper.GetChild(parent, i);
            if (child is FrameworkElement { Name: "Tile" } tile) return tile;
            if (FindTile(child) is { } found) return found;
        }
        return null;
    }

    private void Search_TextChanged(object sender, TextChangedEventArgs e) => RefreshResults();

    private void RefreshResults()
    {
        bool active = !string.IsNullOrWhiteSpace(Search.Text);
        Nav.Visibility = active ? Visibility.Collapsed : Visibility.Visible;
        if (active) _index ??= new SettingsSearch(Loc.Keys, Loc.T, Loc.InEnglish);
        Results.ItemsSource = active ? _index!.Find(Search.Text) : null;
        bool found = Results.Items.Count > 0;
        Results.Visibility = found ? Visibility.Visible : Visibility.Collapsed;
        NoResults.Visibility = active && !found ? Visibility.Visible : Visibility.Collapsed;
        if (found)
        {
            Results.SelectedIndex = 0;
            Results.ScrollIntoView(Results.SelectedItem);
        }
    }

    private void Search_KeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Escape)
        {
            Search.Clear();
            if (_previousFocus is UIElement { IsVisible: true } previous) previous.Focus();
            else Nav.Focus();
            _previousFocus = null;
        }
        else if (Results.Items.Count == 0) return;
        else if (e.Key == Key.Enter && Results.SelectedItem is SearchHit hit) JumpTo(hit);
        else if (e.Key is Key.Up or Key.Down)
        {
            Results.SelectedIndex = Math.Clamp(Results.SelectedIndex + (e.Key == Key.Down ? 1 : -1), 0, Results.Items.Count - 1);
            Results.ScrollIntoView(Results.SelectedItem);
        }
        else return;
        e.Handled = true;
    }

    private void Result_Click(object sender, MouseButtonEventArgs e)
    {
        if (e.OriginalSource is DependencyObject source &&
            ItemsControl.ContainerFromElement(Results, source) is ListBoxItem { DataContext: SearchHit hit })
        {
            JumpTo(hit);
            e.Handled = true;
        }
    }

    private static IEnumerable<FrameworkElement> Elements(DependencyObject root)
    {
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(root); i++)
        {
            var child = VisualTreeHelper.GetChild(root, i);
            if (child is FrameworkElement element) yield return element;
            foreach (var descendant in Elements(child)) yield return descendant;
        }
    }

    private void JumpTo(SearchHit hit)
    {
        Search.Clear();
        _previousFocus = null;
        var item = _items.First(i => i.Id == hit.Page);
        if (Nav.SelectedItem == item) RevealSelection();
        else Nav.SelectedItem = item;
        Dispatcher.BeginInvoke(DispatcherPriority.Loaded, () =>
        {
            if (Nav.SelectedItem != item || Search.Text.Length != 0) return;
            PageHost.UpdateLayout();
            var elements = Elements(PageHost).Where(x => x.IsVisible);
            FrameworkElement? target = elements.FirstOrDefault(x => x is SettingRow row && row.Title == hit.Title)
                ?? elements.FirstOrDefault(x => x is TextBlock text && text.Text == hit.Title);
            if (target is null)
            {
                Scroller.ScrollToTop();
                Nav.Focus();
                return;
            }
            target.BringIntoView();
            var focus = Elements(target).FirstOrDefault(x => x.IsEnabled && x.IsVisible && x.Focusable &&
                KeyboardNavigation.GetIsTabStop(x));
            if (focus is not null) focus.Focus();
            else
            {
                target.Focusable = true;
                KeyboardNavigation.SetIsTabStop(target, false);
                target.Focus();
            }
        });
    }

    // --snapshot <dir>: renders every page of this window (only this window) to PNG, then
    // closes. Used to check the layout without looking at the desktop.
    private async Task RunSnapshotsChecked(string dir)
    {
        try { await RunSnapshots(dir); }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex);
            try { File.WriteAllText(System.IO.Path.Combine(dir, "snapshot-error.txt"), ex.ToString()); }
            catch (Exception io) when (io is IOException or UnauthorizedAccessException) { }
            Application.Current.Shutdown(1);
        }
    }

    private async Task RunSnapshots(string dir)
    {
        Directory.CreateDirectory(dir);
        var pages = _items.Select((item, index) => (item.Id, File: $"page{index}.png"))
                          .ToDictionary(entry => entry.Id, entry => entry.File);
        await File.WriteAllTextAsync(System.IO.Path.Combine(dir, "pages.json"),
                                     System.Text.Json.JsonSerializer.Serialize(pages));
        bool scaleMatrix = Environment.GetCommandLineArgs().Contains("--snapshot-scales");
        bool review = Environment.GetCommandLineArgs().Contains("--snapshot-review");
        for (int i = 0; i < _items.Count; i++)
        {
            Nav.SelectedIndex = i;
            await Dispatcher.InvokeAsync(UpdateLayout, DispatcherPriority.ApplicationIdle);
            if (review) ReviewLayout(PageIds[i]);
            await Capture(dir, $"page{i}.png");
            if (scaleMatrix)
            {
                // Render the live WPF drawing tree at each target density. This
                // does not change Windows DPI or simulate a monitor transition.
                foreach (int percent in new[] { 100, 125, 150, 175, 200 })
                {
                    var target = new DpiScale(percent / 100.0, percent / 100.0);
                    await Capture(dir, $"scale-{percent}-page{i}.png", target);
                }
            }
            if (Scroller.ScrollableHeight > 0)
            {
                await CheckEnd(PageIds[i]);
                await Capture(dir, $"page{i}-end.png");
            }
        }
        if (review) await ReviewSnapshots(dir);

        // Only the mesh changes between these captures. All pages and sheets stay settled.
        Nav.SelectedIndex = PageIndex("animations");
        await Dispatcher.InvokeAsync(UpdateLayout, DispatcherPriority.ApplicationIdle);
        var preview = ((AnimationsPage)PageHost.Content).Preview;
        double[] progress = [0.18, 0.39, 0.62, 0.84];
        for (int f = 0; f < progress.Length; ++f)
        {
            preview.RenderMinimizeFrame(progress[f]);
            await Capture(dir, $"genie{f}.png");
        }
        preview.RenderMinimizeFrame(0);
        UpdateSheet.Show(new UpdateState("available", Project.Version, "9.9.0", null, null, SampleNotes));
        await Dispatcher.InvokeAsync(UpdateLayout, DispatcherPriority.ApplicationIdle);
        await Capture(dir, "update.png");
        UpdateSheet.ShowNotes();
        await Dispatcher.InvokeAsync(UpdateLayout, DispatcherPriority.ApplicationIdle);
        await Capture(dir, "update-notes.png");
        // The welcome sheet of a new install (closed without a choice: nothing is saved).
        UpdateSheet.Visibility = Visibility.Collapsed;
        WelcomeSheet.Show();
        await Dispatcher.InvokeAsync(UpdateLayout, DispatcherPriority.ApplicationIdle);
        await Capture(dir, "welcome.png");
        Close();
    }

    // Release notes as GitHub has them (a CHANGELOG.md section), for --snapshot only.
    private const string SampleNotes = """
        ### Added

        - A third animation style, **Scale**: the window shrinks into its taskbar icon in one
          smooth glide and melts away, like the scale effect of macOS (Settings → Animations).

        ### Changed

        - The animations are smoother and more polished: the window starts and stops moving
          more gently and keeps its shadow all the way.
        - The settings feel smoother: a click on a slider's track glides the knob there.
        - The live preview shows every style the way the desktop does.

        ### Fixed

        - The live preview in **Settings → Animations** has rounded corners again, instead of
          square ones sticking out of its card.
        - After **Show desktop** (Win+D), a window that opened, closed or minimized was animated
          under the desktop widgets; the animation now covers them from the first frame.
        """;

    private async Task Capture(string dir, string name, DpiScale? density = null)
    {
        {
            Root.UpdateLayout();
            var dpi = density ?? VisualTreeHelper.GetDpi(this);
            int w = (int)Math.Round(Root.ActualWidth * dpi.DpiScaleX);
            int h = (int)Math.Round(Root.ActualHeight * dpi.DpiScaleY);
            // Root rendered directly (a VisualBrush would drop the 3D preview), then laid
            // over a plain color standing in for the desktop, so the corners show.
            var content = new RenderTargetBitmap(w, h, dpi.PixelsPerInchX, dpi.PixelsPerInchY, PixelFormats.Pbgra32);
            content.Render(Root);
            var visual = new DrawingVisual();
            using (var dc = visual.RenderOpen())
            {
                var rect = new Rect(0, 0, Root.ActualWidth, Root.ActualHeight);
                // --transparent: only the window (README screenshots); else on a desktop color.
                if (!Environment.GetCommandLineArgs().Contains("--transparent"))
                    dc.DrawRectangle(new SolidColorBrush(Color.FromRgb(0x5A, 0x6E, 0x96)), null, rect);
                // Right-to-left: Frame mirrors Root on screen; Root rendered alone is not.
                if (Loc.IsRightToLeft) dc.PushTransform(new MatrixTransform(-1, 0, 0, 1, rect.Width, 0));
                dc.DrawImage(content, rect);
            }
            var bmp = new RenderTargetBitmap(w, h, dpi.PixelsPerInchX, dpi.PixelsPerInchY, PixelFormats.Pbgra32);
            bmp.Render(visual);
            var png = new PngBitmapEncoder();
            png.Frames.Add(BitmapFrame.Create(bmp));
            await using var fs = File.Create(System.IO.Path.Combine(dir, name));
            png.Save(fs);
        }
    }

    private static Drawing IconShape(string key) => (Drawing)Application.Current.FindResource(key);

    private static Brush Gradient(string top, string bottom)
    {
        var b = new LinearGradientBrush((Color)ColorConverter.ConvertFromString(top),
                                        (Color)ColorConverter.ConvertFromString(bottom), 90);
        b.Freeze();
        return b;
    }
}
