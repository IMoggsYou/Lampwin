// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Effects;

namespace MacWin.Settings.Controls;

/// <summary>macOS segmented control: the white "pill" slides to the chosen segment.</summary>
public sealed class SegmentedControl : Border
{
    public static readonly DependencyProperty SelectedIndexProperty = DependencyProperty.Register(
        nameof(SelectedIndex), typeof(int), typeof(SegmentedControl),
        new FrameworkPropertyMetadata(0, FrameworkPropertyMetadataOptions.BindsTwoWayByDefault,
            (d, _) => ((SegmentedControl)d).UpdatePill(animate: true)));

    public static readonly DependencyProperty ItemsProperty = DependencyProperty.Register(
        nameof(Items), typeof(string), typeof(SegmentedControl),
        new PropertyMetadata("", (d, _) => ((SegmentedControl)d).Build()));

    public static readonly DependencyProperty ItemKeysProperty = DependencyProperty.Register(
        nameof(ItemKeys), typeof(string), typeof(SegmentedControl),
        new PropertyMetadata("", (d, _) => ((SegmentedControl)d).Build()));

    private readonly Grid _grid = new();
    private readonly Border _pill;
    private readonly TranslateTransform _pillShift = new();
    private readonly List<RadioButton> _options = new();

    public int SelectedIndex
    {
        get => (int)GetValue(SelectedIndexProperty);
        set => SetValue(SelectedIndexProperty, value);
    }

    /// <summary>Segment titles separated by "|".</summary>
    public string Items
    {
        get => (string)GetValue(ItemsProperty);
        set => SetValue(ItemsProperty, value);
    }

    /// <summary>Translation keys of the segment titles (i18n/*.json), separated by "|".</summary>
    public string ItemKeys
    {
        get => (string)GetValue(ItemKeysProperty);
        set => SetValue(ItemKeysProperty, value);
    }

    public SegmentedControl()
    {
        CornerRadius = new CornerRadius(7);
        Padding = new Thickness(2);
        MinHeight = 28;
        SetResourceReference(BackgroundProperty, "Brush.SegmentBg");
        _pill = new Border
        {
            CornerRadius = new CornerRadius(5.5),
            HorizontalAlignment = HorizontalAlignment.Left,
            RenderTransform = _pillShift,
            Effect = new DropShadowEffect { BlurRadius = 4, ShadowDepth = 1, Direction = 270, Opacity = 0.16 },
        };
        _pill.SetResourceReference(Border.BackgroundProperty, "Brush.SegmentPill");
        _grid.Children.Add(_pill);
        Child = _grid;
        SizeChanged += (_, _) => UpdatePill(animate: false);
    }

    private void Build()
    {
        foreach (var option in _options) _grid.Children.Remove(option);
        _options.Clear();
        _grid.ColumnDefinitions.Clear();
        const StringSplitOptions split = StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries;
        var titles = ItemKeys.Length > 0
            ? ItemKeys.Split('|', split).Select(Loc.T).ToArray()
            : Items.Split('|', split);
        for (int i = 0; i < titles.Length; i++)
        {
            _grid.ColumnDefinitions.Add(new ColumnDefinition());
            var option = new RadioButton
            {
                Content = titles[i],
                FontSize = 12.5,
            };
            option.SetResourceReference(StyleProperty, "SegmentOption");
            AutomationProperties.SetName(option, titles[i]);
            int index = i;
            option.Checked += (_, _) =>
            {
                if (SelectedIndex != index) SetCurrentValue(SelectedIndexProperty, index);
            };
            option.PreviewKeyDown += (_, e) =>
            {
                if (Keyboard.Modifiers != ModifierKeys.None) return;
                int next = Navigate(index, _options.Count, e.Key, FlowDirection);
                if (next < 0) return;
                e.Handled = true;
                _options[next].Focus();
                _options[next].IsChecked = true;
            };
            Grid.SetColumn(option, i);
            _grid.Children.Add(option);
            _options.Add(option);
        }
        Grid.SetColumnSpan(_pill, Math.Max(1, titles.Length));
        InvalidateMeasure();
        UpdatePill(animate: false);
    }

    // One Tab stop per group. Only the horizontal arrows mirror in RTL.
    internal static int Navigate(int index, int count, Key key, FlowDirection flow)
    {
        int right = flow == FlowDirection.RightToLeft ? -1 : 1;
        if (count < 1) return -1;
        return key switch
        {
            Key.Right => (index + right + count) % count,
            Key.Left => (index - right + count) % count,
            Key.Down => (index + 1) % count,
            Key.Up => (index + count - 1) % count,
            Key.Home => 0,
            Key.End => count - 1,
            Key.Enter => index,
            _ => -1,
        };
    }

    // Equal segments, each as wide as the longest title (measured semibold, the way the
    // selected one is drawn) - so translations never get cut off.
    protected override Size MeasureOverride(Size constraint)
    {
        Size size = base.MeasureOverride(constraint);
        double widest = 0;
        foreach (var label in _options)
        {
            var text = new FormattedText((string)label.Content, System.Globalization.CultureInfo.CurrentUICulture, Loc.FlowDirection,
                                         new Typeface(label.FontFamily, label.FontStyle, FontWeights.SemiBold, label.FontStretch),
                                         label.FontSize, Brushes.Black, VisualTreeHelper.GetDpi(this).PixelsPerDip);
            widest = Math.Max(widest, text.WidthIncludingTrailingWhitespace);
        }
        double wanted = _options.Count * Math.Ceiling(widest + 24) + Padding.Left + Padding.Right;
        return new Size(Math.Min(Math.Max(size.Width, wanted), constraint.Width), size.Height);
    }

    internal bool SelectionSettled => _options.Count == 0 || Math.Abs(_pillShift.X -
        _pill.Width * Math.Clamp(SelectedIndex, 0, _options.Count - 1)) <= 1;

    private void UpdatePill(bool animate)
    {
        int count = _options.Count;
        if (count == 0) return;
        for (int i = 0; i < count; i++)
        {
            _options[i].IsTabStop = i == Math.Clamp(SelectedIndex, 0, count - 1);
            _options[i].IsChecked = i == SelectedIndex;
        }
        double inner = ActualWidth - Padding.Left - Padding.Right;
        if (inner <= 0) return;
        double segment = inner / count;
        _pill.Width = segment;
        double x = segment * Math.Clamp(SelectedIndex, 0, count - 1);
        if (animate && Motion.On)
        {
            var anim = new ControlTransition(x, TimeSpan.FromMilliseconds(180))
            {
                EasingFunction = new QuarticEase { EasingMode = EasingMode.EaseOut },
            };
            _pillShift.BeginAnimation(TranslateTransform.XProperty, anim, HandoffBehavior.SnapshotAndReplace);
        }
        else
        {
            _pillShift.BeginAnimation(TranslateTransform.XProperty, null);
            _pillShift.X = x;
        }
    }
}
