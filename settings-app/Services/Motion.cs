// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Windows;
using System.Windows.Media.Animation;

namespace MacWin.Settings;

/// <summary>Windows' "Animation effects" (Accessibility > Visual effects): with them off,
/// this window moves nothing either - pages, menus and sliders change at once.</summary>
internal static class Motion
{
    public static bool On => SystemParameters.ClientAreaAnimation;
}

// Style timelines are frozen by WPF. Consult the live preference when sampling
// the clock so a switch or checkbox always reaches the correct final state.
public sealed class ControlTransition : DoubleAnimation
{
    protected override Freezable CreateInstanceCore() => new ControlTransition();

    protected override double GetCurrentValueCore(double origin, double destination, AnimationClock clock) =>
        !Motion.On && To is double end ? end : base.GetCurrentValueCore(origin, destination, clock);
}
