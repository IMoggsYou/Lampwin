// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Windows;
using System.Windows.Controls;
using System.Windows.Documents;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Animation;

namespace MacWin.Settings.Controls;

/// <summary>
/// "MacWin X is available": the new version, a few lines of what changed and, folded
/// away, the whole release notes; Update now / Not now / Don't show this again.
/// </summary>
public partial class UpdateSheet : UserControl
{
    private const int SummaryItems = 4;
    private const double MaxNotesHeight = 320;
    private static readonly TimeSpan Fold = TimeSpan.FromMilliseconds(200);

    private UpdateState? _update;
    private double _summaryHeight;

    /// <summary>The sheet went away: true when the user chose to update.</summary>
    public event Action<bool>? Finished;

    private IInputElement? _focusBefore;

    public bool IsOpen { get; private set; }

    public bool DontShowAgain => DontShow.IsChecked == true;

    public UpdateSheet()
    {
        InitializeComponent();
    }

    internal void Show(UpdateState update)
    {
        _update = update;
        var notes = ReleaseNotes.Parse(update.Notes);
        Heading.Text = Loc.F("settings.update.title", update.Latest);
        Subheading.Text = Loc.F("settings.update.subtitle", update.Current ?? Project.Version);
        FillSummary(notes);
        FillNotes(notes);
        NotesToggle.Visibility = notes.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
        NotesToggle.IsChecked = false;
        NotesToggle.Content = Loc.T("settings.update.showNotes");
        SetNotesHeight(double.NaN, 0, 0);
        DontShow.IsChecked = false;

        _focusBefore = Keyboard.FocusedElement;
        Sheet.IsEnabled = true;
        Body.ScrollToTop();
        IsOpen = true;
        Visibility = Visibility.Visible;
        SheetMotion.Open(Dim, Sheet, SheetShift, SheetScale);
        Dispatcher.BeginInvoke(System.Windows.Threading.DispatcherPriority.Input, () =>
        {
            if (IsOpen && !App.Snapshot && Window.GetWindow(this)?.IsActive == true) LaterButton.Focus();
        });
    }

    /// <summary>Opens the full changelog (also for --snapshot).</summary>
    public void ShowNotes() => NotesToggle.IsChecked = true;

    private void Close(bool install)
    {
        if (!IsOpen) return;
        IsOpen = false;
        Sheet.IsEnabled = false;
        SheetMotion.Close(Dim, Sheet, SheetShift, SheetScale, () =>
        {
            if (IsOpen) return;
            Visibility = Visibility.Collapsed;
            if (!App.Snapshot && Window.GetWindow(this)?.IsActive == true) _focusBefore?.Focus();
            _focusBefore = null;
            Finished?.Invoke(install);
        });
    }

    private void FillSummary(ReleaseNotes notes)
    {
        SummaryList.Children.Clear();
        if (notes.Count == 0)
        {
            SummaryList.Children.Add(new TextBlock
            {
                Text = Loc.T("settings.update.noNotes"),
                Style = (Style)FindResource("Text.Secondary"),
                FontSize = 12,
            });
            return;
        }
        foreach (string item in notes.Items.Take(SummaryItems))
            SummaryList.Children.Add(Bullet(new TextBlock { Text = ReleaseNotes.Gist(item) }, 2));
        if (notes.Count > SummaryItems)
        {
            SummaryList.Children.Add(new TextBlock
            {
                Text = Loc.F("settings.update.more", notes.Count - SummaryItems),
                Style = (Style)FindResource("Text.Secondary"),
                FontSize = 12,
                Margin = new Thickness(0, 4, 0, 0),
            });
        }
    }

    private void FillNotes(ReleaseNotes notes)
    {
        NotesList.Children.Clear();
        foreach (var section in notes.Sections)
        {
            if (section.Heading.Length > 0)
            {
                NotesList.Children.Add(new TextBlock
                {
                    Text = SectionName(section.Heading),
                    FontWeight = FontWeights.SemiBold,
                    FontSize = 12.5,
                    Margin = new Thickness(0, 10, 0, 3),
                });
            }
            foreach (string item in section.Items)
            {
                var text = new TextBlock { LineHeight = 17 };
                foreach (var (span, bold) in ReleaseNotes.Spans(item))
                    text.Inlines.Add(new Run(span) { FontWeight = bold ? FontWeights.SemiBold : FontWeights.Normal });
                NotesList.Children.Add(Bullet(text, 4));
            }
        }
    }

    // Keep a Changelog's headings in the reader's language; anything else as written.
    private static string SectionName(string heading)
    {
        string key = "settings.update.section." + heading.ToLowerInvariant();
        return heading.ToLowerInvariant() is "added" or "changed" or "deprecated" or "fixed" or "removed" or "security"
            ? Loc.T(key)
            : heading;
    }

    private static Grid Bullet(TextBlock text, double gap)
    {
        text.FontSize = 12;
        text.TextWrapping = TextWrapping.Wrap;
        var row = new Grid { Margin = new Thickness(0, gap / 2, 0, gap / 2) };
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(14) });
        row.ColumnDefinitions.Add(new ColumnDefinition());
        var dot = new TextBlock { Text = "•", FontSize = 12 };
        dot.SetResourceReference(TextBlock.ForegroundProperty, "Brush.TextSecondary");
        Grid.SetColumn(text, 1);
        row.Children.Add(dot);
        row.Children.Add(text);
        return row;
    }

    // The summary folds away as the full list unfolds (and back), in one movement; the
    // list gets the room the window has under the sheet, at most MaxNotesHeight.
    private void NotesToggle_Changed(object sender, RoutedEventArgs e)
    {
        bool open = NotesToggle.IsChecked == true;
        NotesToggle.Content = Loc.T(open ? "settings.update.hideNotes" : "settings.update.showNotes");
        var ease = new QuinticEase { EasingMode = EasingMode.EaseOut };
        if (open)
        {
            UpdateLayout();
            if (!SummaryBox.HasAnimatedProperties || _summaryHeight <= 0)
                _summaryHeight = SummaryBox.ActualHeight;
            double width = Math.Max(1, NotesScroller.ActualWidth > 0 ? NotesScroller.ActualWidth : Sheet.Width - 46);
            NotesList.Measure(new Size(width, double.PositiveInfinity));
            double natural = NotesList.DesiredSize.Height + NotesBox.Padding.Top + 2;
            double room = ActualHeight - Sheet.Margin.Top - Sheet.Margin.Bottom - (Sheet.ActualHeight - _summaryHeight);
            double target = Math.Min(natural, Math.Min(MaxNotesHeight, Math.Max(room, 120)));
            if (!Motion.On)
            {
                SetNotesHeight(0, target, 1);
                NotesScroller.ScrollToTop();
                return;
            }
            NotesBox.Visibility = Visibility.Visible;
            var fold = new ControlTransition(SummaryBox.ActualHeight, 0, Fold) { EasingFunction = ease };
            fold.Completed += (_, _) =>
            {
                if (NotesToggle.IsChecked == true) SummaryBox.Visibility = Visibility.Collapsed;
            };
            SummaryBox.BeginAnimation(HeightProperty, fold);
            NotesBox.BeginAnimation(HeightProperty, new ControlTransition(NotesBox.ActualHeight, target, Fold) { EasingFunction = ease });
            NotesBox.BeginAnimation(OpacityProperty, new ControlTransition(1, TimeSpan.FromMilliseconds(165)));
            NotesScroller.ScrollToTop();
        }
        else
        {
            if (!Motion.On)
            {
                SetNotesHeight(double.NaN, 0, 0);
                return;
            }
            double start = SummaryBox.Visibility == Visibility.Collapsed ? 0 : SummaryBox.ActualHeight;
            SummaryBox.Visibility = Visibility.Visible;
            var back = new ControlTransition(start, _summaryHeight, Fold) { EasingFunction = ease };
            // Back to its own height once there (the texts may change with the language).
            back.Completed += (_, _) =>
            {
                if (NotesToggle.IsChecked != true) SetNotesHeight(double.NaN, 0, 0);
            };
            SummaryBox.BeginAnimation(HeightProperty, back);
            NotesBox.BeginAnimation(HeightProperty, new ControlTransition(0, Fold) { EasingFunction = ease });
            NotesBox.BeginAnimation(OpacityProperty, new ControlTransition(0, TimeSpan.FromMilliseconds(200)));
        }
    }

    private void SetNotesHeight(double summary, double notes, double opacity)
    {
        SummaryBox.BeginAnimation(HeightProperty, null);
        NotesBox.BeginAnimation(HeightProperty, null);
        NotesBox.BeginAnimation(OpacityProperty, null);
        SummaryBox.Visibility = summary == 0 ? Visibility.Collapsed : Visibility.Visible;
        NotesBox.Visibility = notes == 0 ? Visibility.Collapsed : Visibility.Visible;
        SummaryBox.Height = summary;
        NotesBox.Height = notes;
        NotesBox.Opacity = opacity;
    }

    private void Sheet_PreviewKeyDown(object sender, KeyEventArgs e)
    {
        if (!IsOpen) return;
        if (e.Key == Key.Escape)
        {
            Close(false);
            e.Handled = true;
        }
    }

    private void Install_Click(object sender, RoutedEventArgs e) => Close(true);

    private void Later_Click(object sender, RoutedEventArgs e) => Close(false);

    private void ReleasePage_Click(object sender, RoutedEventArgs e) =>
        HostControl.OpenUrl(_update?.NotesUrl ?? Project.ReleasesUrl);
}
