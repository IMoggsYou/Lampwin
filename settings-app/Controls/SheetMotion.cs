// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Animation;

namespace MacWin.Settings.Controls;

internal static class SheetMotion
{
    internal static void Open(UIElement dim, UIElement sheet, TranslateTransform shift, ScaleTransform scale)
    {
        // Set the resting values first. Reduced motion needs no animation clock,
        // even if the previous close left a held transform on this instance.
        double shade = Theme.IsDark ? 0.38 : 0.18;
        dim.BeginAnimation(UIElement.OpacityProperty, null);
        sheet.BeginAnimation(UIElement.OpacityProperty, null);
        shift.BeginAnimation(TranslateTransform.YProperty, null);
        scale.BeginAnimation(ScaleTransform.ScaleXProperty, null);
        scale.BeginAnimation(ScaleTransform.ScaleYProperty, null);
        dim.Opacity = shade;
        sheet.Opacity = 1;
        if (!Motion.On) return;
        var ease = new QuinticEase { EasingMode = EasingMode.EaseOut };
        var duration = TimeSpan.FromMilliseconds(210);
        dim.BeginAnimation(UIElement.OpacityProperty, new ControlTransition(0, shade, TimeSpan.FromMilliseconds(180)));
        sheet.BeginAnimation(UIElement.OpacityProperty, new ControlTransition(0, 1, TimeSpan.FromMilliseconds(180)));
        shift.BeginAnimation(TranslateTransform.YProperty, new ControlTransition(-8, 0, duration) { EasingFunction = ease });
        var grow = new ControlTransition(0.987, 1, duration) { EasingFunction = ease };
        scale.BeginAnimation(ScaleTransform.ScaleXProperty, grow);
        scale.BeginAnimation(ScaleTransform.ScaleYProperty, grow);
    }

    internal static void Close(UIElement dim, UIElement sheet, TranslateTransform shift, ScaleTransform scale, Action finish)
    {
        if (!Motion.On)
        {
            finish();
            return;
        }
        var ease = new CubicEase { EasingMode = EasingMode.EaseIn };
        var duration = TimeSpan.FromMilliseconds(145);
        var fade = new ControlTransition(0, duration);
        fade.Completed += (_, _) => finish();
        dim.BeginAnimation(UIElement.OpacityProperty, new ControlTransition(0, duration));
        sheet.BeginAnimation(UIElement.OpacityProperty, fade);
        shift.BeginAnimation(TranslateTransform.YProperty, new ControlTransition(-5, duration) { EasingFunction = ease });
        var shrink = new ControlTransition(0.99, duration) { EasingFunction = ease };
        scale.BeginAnimation(ScaleTransform.ScaleXProperty, shrink);
        scale.BeginAnimation(ScaleTransform.ScaleYProperty, shrink);
    }
}
