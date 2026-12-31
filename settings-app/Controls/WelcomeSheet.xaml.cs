// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace MacWin.Settings.Controls;

/// <summary>
/// The first time the settings open after a new install: three looks to start from (all of
/// it can be changed later) and, if wanted, a clock and a calendar on the desktop.
/// </summary>
public partial class WelcomeSheet : UserControl
{
    /// <summary>The sheet went away (the choice is in the model by then).</summary>
    public event Action? Finished;
    internal Func<Action<SettingsModel>, bool>? TrySave { get; set; }
    private bool _closing;

    private IInputElement? _focusBefore;

    public bool IsOpen { get; private set; }

    public WelcomeSheet()
    {
        InitializeComponent();
        KeepChoice.Checked += (_, _) => AddWidgets.IsChecked = false;
    }

    public void Show()
    {
        _focusBefore = Keyboard.FocusedElement;
        _closing = false;
        Sheet.IsEnabled = true;
        SaveError.Visibility = Visibility.Collapsed;
        Body.ScrollToTop();
        IsOpen = true;
        Visibility = Visibility.Visible;
        SheetMotion.Open(Dim, Sheet, SheetShift, SheetScale);
        Dispatcher.BeginInvoke(System.Windows.Threading.DispatcherPriority.Input, () =>
        {
            if (IsOpen && !App.Snapshot && Window.GetWindow(this)?.IsActive == true) StartButton.Focus();
        });
    }

    private void Close()
    {
        if (!IsOpen || _closing) return;
        if (TrySave?.Invoke(ApplyChoice) != true)
        {
            SaveError.Visibility = Visibility.Visible;
            StartButton.Focus();
            return;
        }
        // Keep the update sheet queued until this one is completely gone.
        _closing = true;
        Sheet.IsEnabled = false;
        SheetMotion.Close(Dim, Sheet, SheetShift, SheetScale, () =>
        {
            if (!_closing) return;
            _closing = false;
            IsOpen = false;
            Visibility = Visibility.Collapsed;
            if (!App.Snapshot && Window.GetWindow(this)?.IsActive == true) _focusBefore?.Focus();
            _focusBefore = null;
            Finished?.Invoke();
        });
    }

    private void ApplyChoice(SettingsModel m)
    {
        if (MacChoice.IsChecked == true)
        {
            // The genie everywhere, squircle corners, Exposé in the top-left corner and
            // the desktop in the bottom-right one.
            m.Style = 1;
            m.OpenEffect = m.CloseEffect = 1;
            m.CornerSmoothing = 100;
            m.CornerRadius = 15;
            m.Corners = [1, 0, 0, 2];
            m.OverviewHotkey = true;
        }
        else if (CalmChoice.IsChecked == true)
        {
            // Short, soft movements and Windows 11's own corners.
            m.Style = 2;
            m.OpenEffect = m.CloseEffect = 4;
            m.DurationMs = 300;
            m.OpenDurationMs = 300;
            m.CloseDurationMs = 250;
            m.CornerSmoothing = 0;
            m.CornerRadius = 8;
            m.OverviewHotkey = true;
        }
        if (AddWidgets.IsChecked == true && m.Widgets.Count == 0)
        {
            m.Widgets.Add(new WidgetEntry { Id = WidgetEntry.NewId(), Kind = "clock" });
            m.Widgets.Add(new WidgetEntry { Id = WidgetEntry.NewId(), Kind = "calendar" });
        }
    }

    private void Sheet_PreviewKeyDown(object sender, KeyEventArgs e)
    {
        if (!IsOpen || e.Key is not (Key.Escape or Key.Enter)) return;
        // Escape keeps the settings as they are.
        if (e.Key == Key.Escape)
        {
            KeepChoice.IsChecked = true;
            AddWidgets.IsChecked = false;
        }
        Close();
        e.Handled = true;
    }

    private void Start_Click(object sender, RoutedEventArgs e) => Close();
}
