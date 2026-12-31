// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Windows;
using System.Windows.Controls;
using System.Windows.Automation;
using System.Windows.Data;
using System.Windows.Controls.Primitives;

namespace MacWin.Settings.Controls;

/// <summary>One row of a settings group: title and description on the left, the control
/// (the row's content) on the right. Template in Theme/Styles.xaml.</summary>
public sealed class SettingRow : ContentControl
{
    protected override void OnContentChanged(object oldContent, object newContent)
    {
        base.OnContentChanged(oldContent, newContent);
        if (newContent is not (ToggleButton or Slider or ComboBox or TextBox)) return;
        var element = (FrameworkElement)newContent;
        if (element.ReadLocalValue(AutomationProperties.NameProperty) == DependencyProperty.UnsetValue)
            BindingOperations.SetBinding(element, AutomationProperties.NameProperty, new Binding(nameof(Title)) { Source = this });
        if (element.ReadLocalValue(AutomationProperties.HelpTextProperty) == DependencyProperty.UnsetValue)
            BindingOperations.SetBinding(element, AutomationProperties.HelpTextProperty, new Binding(nameof(Description)) { Source = this });
    }

    public static readonly DependencyProperty TitleProperty =
        DependencyProperty.Register(nameof(Title), typeof(string), typeof(SettingRow), new PropertyMetadata(""));

    public static readonly DependencyProperty DescriptionProperty =
        DependencyProperty.Register(nameof(Description), typeof(string), typeof(SettingRow), new PropertyMetadata(null));

    public string Title
    {
        get => (string)GetValue(TitleProperty);
        set => SetValue(TitleProperty, value);
    }

    public string? Description
    {
        get => (string?)GetValue(DescriptionProperty);
        set => SetValue(DescriptionProperty, value);
    }
}

/// <summary>Measure the actual command group before deciding how much room is left for its label.</summary>
public sealed class RowLayout : Panel
{
    private bool _stack;
    private const double Gap = 16;

    protected override Size MeasureOverride(Size available)
    {
        if (InternalChildren.Count != 2) return default;
        var text = InternalChildren[0];
        var action = InternalChildren[1];
        action.Measure(available);
        var width = action.DesiredSize.Width;
        _stack = width > 0 && available.Width - width - Gap < 210;
        text.Measure(new Size(_stack || width == 0 ? available.Width : Math.Max(0, available.Width - width - Gap),
                              double.PositiveInfinity));
        return _stack ? new Size(Math.Max(width, text.DesiredSize.Width),
                                text.DesiredSize.Height + 9 + action.DesiredSize.Height)
            : new Size(text.DesiredSize.Width + (width > 0 ? width + Gap : 0),
                       Math.Max(text.DesiredSize.Height, action.DesiredSize.Height));
    }

    protected override Size ArrangeOverride(Size size)
    {
        if (InternalChildren.Count != 2) return size;
        var text = InternalChildren[0];
        var action = InternalChildren[1];
        double w = Math.Min(size.Width, action.DesiredSize.Width);
        if (_stack)
        {
            text.Arrange(new Rect(0, 0, size.Width, text.DesiredSize.Height));
            action.Arrange(new Rect(0, text.DesiredSize.Height + 9, size.Width, action.DesiredSize.Height));
        }
        else
        {
            text.Arrange(new Rect(0, 0, Math.Max(0, size.Width - (w > 0 ? w + Gap : 0)), size.Height));
            action.Arrange(new Rect(size.Width - w, 0, w, size.Height));
        }
        return size;
    }
}
