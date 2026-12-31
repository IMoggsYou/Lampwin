// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;
using System.Windows.Media;
using MacWin.Settings.Controls;
using MacWin.Settings.Pages;

namespace MacWin.Settings;

public partial class MainWindow
{
    private readonly List<string> _layoutReport = [];

    private void CheckNavigation(string page)
    {
        if (Nav.ItemContainerGenerator.ContainerFromItem(Nav.SelectedItem) is not ListBoxItem selected)
            throw new InvalidOperationException($"Missing navigation item for {page}");
        var bounds = selected.TransformToAncestor(Nav).TransformBounds(new Rect(selected.RenderSize));
        if (bounds.Top < -1 || bounds.Bottom > Nav.ActualHeight + 1 || bounds.Height <= 0)
        {
            var scroll = Elements(Nav).OfType<ScrollViewer>().First();
            throw new InvalidOperationException($"Hidden navigation item for {page}: {bounds} in {Nav.RenderSize}, " +
                $"viewport {scroll.ViewportHeight}, offset {scroll.VerticalOffset} of {scroll.ScrollableHeight}");
        }
    }

    private void ReviewLayout(string page)
    {
        CheckNavigation(page);
        foreach (var group in Elements(PageHost).OfType<SegmentedControl>().Where(g => g.IsVisible))
            if (!group.SelectionSettled) throw new InvalidOperationException($"Unsettled selection in {page}");
        int count = 0;
        foreach (var row in Elements(PageHost).OfType<RowLayout>().Where(r => r.IsVisible))
        {
            if (row.Children.Count != 2) throw new InvalidOperationException($"Missing row content in {page}");
            Rect Bounds(UIElement item) => item.TransformToAncestor(row).TransformBounds(new Rect(item.RenderSize));
            var text = Bounds(row.Children[0]);
            var control = Bounds(row.Children[1]);
            if (text.Width <= 0 || control.Width <= 0) continue;
            var overlap = Rect.Intersect(text, control);
            // Rounding is per element at fractional DPI. Allow one DIP on a common edge.
            if ((overlap.Width > 1 && overlap.Height > 1) || control.Left < -1 || text.Left < -1 ||
                Math.Max(text.Right, control.Right) > row.ActualWidth + 1 ||
                Math.Max(text.Bottom, control.Bottom) > row.ActualHeight + 1)
                throw new InvalidOperationException($"Layout {page} {Width}x{Height}, row {count}: {text} / {control} in {row.RenderSize}");
            count++;
        }
        _layoutReport.Add($"{page} {Width}x{Height} rows={count} scroll={Scroller.ScrollableHeight:0.##}");
    }

    private async Task CheckEnd(string page)
    {
        Scroller.ScrollToEnd();
        await Dispatcher.InvokeAsync(UpdateLayout, DispatcherPriority.ApplicationIdle);
        if (Math.Abs(Scroller.ScrollableHeight - Scroller.VerticalOffset) > 1)
            throw new InvalidOperationException($"Cannot reach the bottom of {page}");
    }

    // Opt-in regression walk through the real controls, with the in-memory snapshot profile only.
    private async Task ReviewSnapshots(string dir)
    {
        if (!App.Snapshot) throw new InvalidOperationException();
        static void Click(Button button) => button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        static void Require(bool ok, string step)
        {
            if (!ok) throw new InvalidOperationException("Snapshot review: " + step);
        }
        async Task Visit(string id)
        {
            Nav.SelectedIndex = PageIndex(id);
            await Dispatcher.InvokeAsync(UpdateLayout, DispatcherPriority.ApplicationIdle);
            Require((Nav.SelectedItem as NavItem)?.Id == id, id);
        }

        string language = Loc.Code;
        await Visit("exclusions");
        var editor = Elements(PageHost).OfType<ProgramList>().First();
        foreach (string name in new[] { " Example.exe ", "EXAMPLE.EXE", "editor.exe" })
        {
            Click(editor.NewButton);
            editor.NameBox.Text = name;
            Click(editor.AddButton);
        }
        Require(editor.Items?.SequenceEqual(["example.exe", "editor.exe"]) == true, "normalize / duplicate");
        UpdateLayout();
        var remove = Elements(editor.List).OfType<Button>().First(b => b.Tag as string == "example.exe");
        Click(remove);
        Require(editor.Items!.Count == 1, "remove");
        Click(editor.UndoButton);
        Require(editor.Items.SequenceEqual(["example.exe", "editor.exe"]), "undo / order");
        Click(editor.NewButton);
        editor.NameBox.Text = "studio.exe";
        await Capture(dir, "rules.png");

        foreach (string id in new[] { "privacy", "tweaks" })
        {
            await Visit(id);
            var page = (PrivacyPage)PageHost.Content;
            var toggles = Elements(page.Groups).OfType<CheckBox>().Take(2).ToArray();
            foreach (var toggle in toggles)
            {
                toggle.IsChecked = !toggle.IsChecked;
                toggle.RaiseEvent(new RoutedEventArgs(CheckBox.ClickEvent));
            }
            Require(toggles.Length == 2 && page.HasPending && page.BottomBar.IsVisible, id + " pending");
            await Visit("general");
            Loc.Apply(language == "ar" ? "pl" : "ar");
            Loc.Apply(language);
            await Visit(id);
            Require(PageHost.Content == page && page.BottomRow.Description == Loc.F("settings.privacy.status.pending", 2),
                    id + " draft across language");
            await Capture(dir, id + "-draft.png");
            Click(page.BottomDiscardButton);
            Require(!page.HasPending && !page.BottomBar.IsVisible, id + " discard");
        }
        await Visit("widgets");
        var widgets = (WidgetsPage)PageHost.Content;
        foreach (var tile in Elements(widgets.Gallery).OfType<Button>().Where(b => b.CommandParameter is string).ToArray())
            Click(tile);
        UpdateLayout();
        Require(Store.Model.Widgets.Count == WidgetEntry.Kinds.Length, "gallery");
        var note = Store.Model.Widgets.First(w => w.IsNotes);
        note.Text = "Lampwin";
        Click(Elements(widgets.OnDesktop).OfType<Button>().First(b => b.DataContext == note &&
            b.Content as string == Loc.T("settings.list.remove")));
        Require(!Store.Model.Widgets.Contains(note), "remove widget");
        Click(widgets.UndoRemove);
        Require(Store.Model.Widgets.Contains(note) && note.Text == "Lampwin", "undo widget");
        Scroller.ScrollToTop();
        await Dispatcher.InvokeAsync(UpdateLayout, DispatcherPriority.ApplicationIdle);
        await Capture(dir, "gallery.png");
        Search.Text = "settings.nav.";
        Require(NoResults.IsVisible && Results.Items.Count == 0, "empty results");
        Search.Text = Loc.T("settings.icons.sets.title");
        var result = Results.Items.OfType<SearchHit>().First(h => h.Key == "settings.icons.sets.title");
        await Capture(dir, "search.png");
        JumpTo(result);
        await Dispatcher.InvokeAsync(UpdateLayout, DispatcherPriority.ApplicationIdle);
        Require(PageHost.Content is AppIconsPage && Search.Text == "", "jump");
        var icons = (AppIconsPage)PageHost.Content;
        ImageSource Sample(string key)
        {
            var item = _items.First(x => x.Id == key);
            var image = new DrawingGroup();
            using (var dc = image.Open())
            {
                dc.DrawRoundedRectangle(item.Tint, null, new Rect(0, 0, 32, 32), 7, 7);
                dc.DrawImage(new DrawingImage(item.Icon), new Rect(6, 6, 20, 20));
            }
            return new DrawingImage(image);
        }
        icons.SetsRow.Description = "Studio.macwinicons";
        icons.PresentChanges([new("editor.exe", "Sky", "Paper"), new("studio.exe", null, "Stone"),
                              new("reader.exe", "Ink", null)], ["Paper"],
                              new() { ["Sky"] = Sample("desktop"), ["Paper"] = Sample("widgets"), ["Ink"] = Sample("animations") },
                              new() { ["Paper"] = Sample("icons"), ["Stone"] = Sample("general") });
        await Dispatcher.InvokeAsync(UpdateLayout, DispatcherPriority.ApplicationIdle);
        Require(icons.Changes.Items.Count == 4 && icons.SetReview.IsVisible, "review icon assignments");
        await Capture(dir, "icon-review.png");
        icons.SetReview.Visibility = Visibility.Collapsed;
        icons.Changes.ItemsSource = null;
        icons.SetsRow.Description = Loc.T("settings.icons.sets.description");
        await Visit("about");
        double width = Width, height = Height;
        Width = MinWidth;
        Height = MinHeight;
        UpdateLayout();
        await Dispatcher.InvokeAsync(UpdateLayout, DispatcherPriority.ApplicationIdle);
        CheckNavigation("about after resize");
        foreach (string id in PageIds)
        {
            await Visit(id);
            ReviewLayout(id);
            await Capture(dir, "compact-" + id + ".png");
            await CheckEnd(id);
            Scroller.ScrollToTop();
        }
        UpdateSheet.Show(new UpdateState("available", Project.Version, "9.9.0", null, null, SampleNotes));
        UpdateLayout();
        UpdateSheet.ShowNotes();
        UpdateLayout();
        await Capture(dir, "compact-update.png");
        Require(UpdateSheet.NotesBox.ActualHeight > 0 && UpdateSheet.SummaryBox.Visibility == Visibility.Collapsed && UpdateSheet.SummaryBox.DesiredSize.Height == 0,
                $"reduced motion notes {UpdateSheet.NotesBox.ActualHeight}, summary {UpdateSheet.SummaryBox.ActualHeight}");
        UpdateSheet.NotesToggle.IsChecked = false;
        UpdateLayout();
        Require(UpdateSheet.NotesBox.Visibility == Visibility.Collapsed && UpdateSheet.SummaryBox.ActualHeight > 0,
                "reduced motion close notes");
        UpdateSheet.Visibility = Visibility.Collapsed;
        WelcomeSheet.Show();
        UpdateLayout();
        Require(!WelcomeSheet.AddWidgets.IsVisible, "existing widgets");
        Store.Model.Widgets.Clear();
        UpdateLayout();
        Require(WelcomeSheet.AddWidgets.IsVisible, "empty desktop");
        await Capture(dir, "compact-welcome.png");

        // Refuse the first commit after staging the real preset. Neither the live
        // model nor the choice should be lost. Retry on the memory-only store.
        int originalStyle = Store.Model.Style;
        WelcomeSheet.CalmChoice.IsChecked = true;
        WelcomeSheet.TrySave = apply =>
        {
            var draft = Store.StageWelcome(apply);
            Require(draft["genie"]?["style"]?.GetValue<string>() == "scale" &&
                    draft["widgets"]?["items"]?.AsArray().Count == 2 && !draft.ContainsKey("welcome"), "staged preset");
            return false;
        };
        Click(WelcomeSheet.StartButton);
        UpdateLayout();
        Require(WelcomeSheet.IsOpen && WelcomeSheet.SaveError.IsVisible && WelcomeSheet.CalmChoice.IsChecked == true &&
                Store.Model.Style == originalStyle && !Store.Model.HasWidgets, "failed preset");
        await Capture(dir, "welcome-error.png");
        WelcomeSheet.KeepChoice.IsChecked = true;
        Require(WelcomeSheet.AddWidgets.IsChecked == false, "keep defaults");
        WelcomeSheet.MacChoice.IsChecked = true;
        WelcomeSheet.AddWidgets.IsChecked = true;
        WelcomeSheet.TrySave = Store.TryFinishWelcome;
        Click(WelcomeSheet.StartButton);
        Require(!WelcomeSheet.IsOpen && Store.Model.Style == 1 && Store.Model.Widgets.Count == 2 &&
                Store.Model.Corners.SequenceEqual([1, 0, 0, 2]), "retry preset");
        Store.Model.Widgets.Clear();
        Width = width;
        Height = height;
        await File.WriteAllLinesAsync(Path.Combine(dir, "layout.txt"), _layoutReport);
        await File.WriteAllTextAsync(System.IO.Path.Combine(dir, "review-ok.txt"),
            "Rules, duplicate, delete, undo, drafts, locale, discard, widget undo, search, jump, compact navigation and preset retry passed.");
    }
}
