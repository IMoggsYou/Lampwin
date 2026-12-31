// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Collections.ObjectModel;
using System.Collections.Specialized;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using Microsoft.Win32;

namespace MacWin.Settings.Controls;

/// <summary>Editable list of program names (matched like the mod: full path, file name, or
/// file name without ".exe"; always lowercase).</summary>
public partial class ProgramList : UserControl
{
    public static readonly DependencyProperty ItemsProperty = DependencyProperty.Register(
        nameof(Items), typeof(ObservableCollection<string>), typeof(ProgramList),
        new PropertyMetadata(null, (d, e) => ((ProgramList)d).OnItemsChanged(e)));

    public ObservableCollection<string>? Items
    {
        get => (ObservableCollection<string>?)GetValue(ItemsProperty);
        set => SetValue(ItemsProperty, value);
    }

    public ProgramList()
    {
        InitializeComponent();
    }

    private void OnItemsChanged(DependencyPropertyChangedEventArgs e)
    {
        if (e.OldValue is INotifyCollectionChanged oldList) oldList.CollectionChanged -= OnCollectionChanged;
        if (e.NewValue is INotifyCollectionChanged newList) newList.CollectionChanged += OnCollectionChanged;
        UpdateEmpty();
    }

    private void OnCollectionChanged(object? sender, NotifyCollectionChangedEventArgs e) => UpdateEmpty();

    private (string Value, int Index)? _removed;

    private void UpdateEmpty()
    {
        bool empty = Items is not { Count: > 0 };
        List.Visibility = !empty ? Visibility.Visible : Visibility.Collapsed;
        EmptyText.Visibility = empty && _removed is null ? Visibility.Visible : Visibility.Collapsed;
        UndoButton.Visibility = _removed is null ? Visibility.Collapsed : Visibility.Visible;
    }

    private void Message(string? key)
    {
        Feedback.Text = key is null ? "" : Loc.T(key);
        Feedback.Visibility = key is null ? Visibility.Collapsed : Visibility.Visible;
        if (key is not null)
            System.Windows.Automation.Peers.UIElementAutomationPeer.FromElement(Feedback)
                ?.RaiseAutomationEvent(System.Windows.Automation.Peers.AutomationEvents.LiveRegionChanged);
    }

    private void New_Click(object sender, RoutedEventArgs e)
    {
        Message(null);
        Actions.Visibility = Visibility.Collapsed;
        Editor.Visibility = Visibility.Visible;
        NameBox.Focus();
    }

    private void EndEdit()
    {
        Editor.Visibility = Visibility.Collapsed;
        Actions.Visibility = Visibility.Visible;
        NameBox.Clear();
        NewButton.Focus();
    }

    private void Cancel_Click(object sender, RoutedEventArgs e) => EndEdit();
    private void NameBox_Changed(object sender, TextChangedEventArgs e)
    {
        if (AddButton is null) return;
        AddButton.IsEnabled = Normalize(NameBox.Text).Length > 0;
        Message(null);
    }

    private static string Normalize(string raw) => raw.Trim().Trim('"').Trim().ToLowerInvariant();

    internal static bool CheckCapacity(DependencyObject owner, IEnumerable<string> values)
    {
        if (SettingsDocument.ProgramListFits(values)) return true;
        MessageBox.Show(Window.GetWindow(owner), Loc.T("settings.list.full"), Project.Name, MessageBoxButton.OK,
                        MessageBoxImage.Warning, MessageBoxResult.OK,
                        Loc.IsRightToLeft ? MessageBoxOptions.RtlReading | MessageBoxOptions.RightAlign : MessageBoxOptions.None);
        return false;
    }

    private void Commit()
    {
        if (Items is null) return;
        string name = Normalize(NameBox.Text);
        if (name.Length == 0) return;
        string? match = Items.FirstOrDefault(x => x.Equals(name, StringComparison.OrdinalIgnoreCase));
        if (match is null)
        {
            if (!SettingsDocument.ProgramListFits(Items.Append(name)))
            {
                Message("settings.list.full");
                NameBox.Focus();
                return;
            }
            Items.Add(name);
        }
        EndEdit();
        SelectRule(match ?? name);
        if (match is not null) Message("settings.list.duplicate");
    }

    private void SelectRule(string name)
    {
        List.SelectedItem = name;
        List.ScrollIntoView(name);
        List.UpdateLayout();
        (List.ItemContainerGenerator.ContainerFromItem(name) as ListBoxItem)?.Focus();
    }

    private void AddName_Click(object sender, RoutedEventArgs e) => Commit();

    private void Editor_KeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Escape) EndEdit();
        else if (e.Key == Key.Enter && NameBox.IsKeyboardFocused) Commit();
        else return;
        e.Handled = true;
    }

    private void AddFromFile_Click(object sender, RoutedEventArgs e)
    {
        var dialog = new OpenFileDialog
        {
            Title = Loc.T("settings.list.dialog.title"),
            Filter = Loc.T("settings.list.dialog.filter"),
            InitialDirectory = Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),
        };
        if (dialog.ShowDialog(Window.GetWindow(this)) != true) return;
        // Show the exact scope before applying a name to all programs with that name.
        NameBox.Text = Path.GetFileName(dialog.FileName);
        NameBox.Focus();
        NameBox.SelectAll();
    }

    private void Remove_Click(object sender, RoutedEventArgs e)
    {
        if (sender is Button { Tag: string name }) RemoveRule(name);
    }

    private void List_KeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key is not (Key.Delete or Key.Back) || List.SelectedItem is not string name) return;
        RemoveRule(name);
        e.Handled = true;
    }

    private void RemoveRule(string name)
    {
        if (Items is null) return;
        int index = Items.IndexOf(name);
        if (index < 0) return;
        Message(null);
        _removed = (name, index);
        Items.RemoveAt(index);
        if (Items.Count > 0) SelectRule(Items[Math.Min(index, Items.Count - 1)]);
        else UndoButton.Focus();
    }

    private void Undo_Click(object sender, RoutedEventArgs e)
    {
        if (Items is null || _removed is not { } last) return;
        var match = Items.FirstOrDefault(x => x.Equals(last.Value, StringComparison.OrdinalIgnoreCase));
        if (match is null && !SettingsDocument.ProgramListFits(Items.Append(last.Value)))
        {
            Message("settings.list.full");
            return;
        }
        _removed = null;
        if (match is null) Items.Insert(Math.Min(last.Index, Items.Count), last.Value);
        UpdateEmpty();
        Message(match is null ? null : "settings.list.duplicate");
        SelectRule(match ?? last.Value);
    }
}
