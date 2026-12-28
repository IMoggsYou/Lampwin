// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using MacWin.Settings.Controls;

namespace MacWin.Settings.Tests;

// These controls never enter a window. The tests do not send any keyboard
// input, touch a profile or invoke an action in the real settings application.
internal static class ControlTests
{
    private static void Require(bool ok, string detail)
    {
        if (!ok) throw new InvalidDataException(detail);
    }

    public static int Run()
    {
        Exception? error = null;
        var thread = new Thread(() =>
        {
            try { CheckSegments(); }
            catch (Exception ex) { error = ex; }
        });
        thread.SetApartmentState(ApartmentState.STA);
        thread.Start();
        thread.Join();
        if (error is null) return 0;
        Console.Error.WriteLine(error);
        return 1;
    }

    private static void CheckSegments()
    {
        foreach (var flow in new[] { FlowDirection.LeftToRight, FlowDirection.RightToLeft })
        {
            foreach (int count in new[] { 2, 3 })
            {
                string[] titles = ["A", "B", "C"];
                var model = new Slider { Minimum = 0, Maximum = count - 1, Value = 1 };
                var group = new SegmentedControl { FlowDirection = flow, Items = string.Join('|', titles[..count]) };
                group.SetBinding(SegmentedControl.SelectedIndexProperty, new Binding("Value")
                {
                    Source = model,
                    Mode = BindingMode.TwoWay,
                    UpdateSourceTrigger = UpdateSourceTrigger.PropertyChanged,
                });
                var choices = ((Grid)group.Child).Children.OfType<RadioButton>().ToArray();
                Require(choices.Length == count && choices[1].IsChecked == true, "Initial selection");
                for (int i = 0; i < count; ++i)
                {
                    int Go(Key key) => SegmentedControl.Navigate(i, count, key, flow);
                    int next = (i + 1) % count, previous = (i + count - 1) % count;
                    Require(Go(Key.Left) == (flow == FlowDirection.LeftToRight ? previous : next), "Left");
                    Require(Go(Key.Right) == (flow == FlowDirection.LeftToRight ? next : previous), "Right");
                    Require(Go(Key.Up) == previous && Go(Key.Down) == next, "Vertical navigation");
                    Require(Go(Key.Home) == 0 && Go(Key.End) == count - 1, "First or last");
                    Require(Go(Key.Enter) == i && Go(Key.Tab) == -1 && Go(Key.Escape) == -1, "Key handling");
                    var peer = new RadioButtonAutomationPeer(choices[i]);
                    Require(peer.GetName() == titles[i], "Accessible title");
                    var item = (ISelectionItemProvider)peer.GetPattern(PatternInterface.SelectionItem)!;
                    item.Select();
                    Require(item.IsSelected && group.SelectedIndex == i && model.Value == i, "Selection binding");
                    Require(choices.Single(option => option.IsTabStop) == choices[i], "Single tab stop");
                    Require(choices.Single(option => option.IsChecked == true) == choices[i], "Exclusive selection");
                }
                model.Value = 0;
                Require(choices[0].IsChecked == true && choices[0].IsTabStop, "Binding after keyboard selection");
                group.Items = "X|Y";
                Require(((Grid)group.Child).Children.OfType<RadioButton>().Count() == 2, "Old options retained");
            }
        }
        Console.WriteLine("Segment controls: keyboard, selection peers, Tab order, bindings and RTL passed.");
    }
}
