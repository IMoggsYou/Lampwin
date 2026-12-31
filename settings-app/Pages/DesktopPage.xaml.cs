// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.IO;
using System.Windows;
using System.Windows.Input;
using System.Windows.Media.Imaging;
using System.Windows.Controls;
using Microsoft.Win32;

namespace MacWin.Settings.Pages;

/// <summary>Hot corners, the window overview and the light / dark schedule (all of them done
/// by MacWin.exe; this page only edits settings.json).</summary>
public partial class DesktopPage : UserControl
{
    private const string OverviewMessage = BuildChannel.Messages + "Overview_v1";

    public DesktopPage()
    {
        InitializeComponent();
        Loaded += (_, _) => RefreshPictures();
        DataContextChanged += (_, _) => { if (IsLoaded) RefreshPictures(); };
        foreach (var box in new[] { TopLeftBox, TopRightBox, BottomLeftBox, BottomRightBox })
        {
            foreach (string action in SettingsModel.CornerActionNames)
                box.Items.Add(new ComboBoxItem { Content = Loc.T($"settings.desktop.action.{action}") });
        }
    }

    private SettingsModel? Model => DataContext as SettingsModel;

    private async void ShowOverview_Click(object sender, RoutedEventArgs e)
    {
        if (App.Snapshot || sender is not Button button) return;
        button.IsEnabled = false;
        try
        {
            bool ready = await HostControl.EnsureRunningAsync();
            if (IsLoaded && (!ready || !HostControl.Post(OverviewMessage, 0)) && Window.GetWindow(this) is MainWindow window)
                window.ShowOperationFailure();
        }
        finally
        {
            button.IsEnabled = true;
        }
    }

    private void RefreshPictures()
    {
        if (Model is not { } model || App.Snapshot) return;
        Thumbnail(DayPreview, model.DayWallpaper);
        Thumbnail(NightPreview, model.NightWallpaper);
    }

    private static async void Thumbnail(Image preview, string path)
    {
        preview.Tag = path;
        preview.Source = null;
        preview.Visibility = Visibility.Collapsed;
        if (string.IsNullOrEmpty(path)) return;
        var image = await Task.Run(() =>
        {
            try
            {
                // Imported paths must never make this preview fetch a remote resource.
                if (!Path.IsPathFullyQualified(path) || path.StartsWith(@"\", StringComparison.Ordinal) ||
                    new DriveInfo(Path.GetPathRoot(path)!).DriveType != DriveType.Fixed) return null;
                using var stream = File.OpenRead(path);
                if (stream.Length > 64 * 1024 * 1024) return null;
                var bitmap = new BitmapImage();
                bitmap.BeginInit();
                bitmap.StreamSource = stream;
                bitmap.CacheOption = BitmapCacheOption.OnLoad;
                bitmap.DecodePixelWidth = 160;
                bitmap.EndInit();
                bitmap.Freeze();
                return bitmap;
            }
            catch (Exception ex) when (ex is IOException or NotSupportedException or UnauthorizedAccessException
                                       or FormatException or ArgumentException or InvalidOperationException
                                       or System.Runtime.InteropServices.COMException) { return null; }
        });
        if (preview.Tag as string != path) return;
        preview.Source = image;
        preview.Visibility = image is null ? Visibility.Collapsed : Visibility.Visible;
        if (preview.Parent is StackPanel actions && actions.Children[1] is Button choose)
            choose.ToolTip = image is null ? Loc.T("settings.desktop.noPreview") : Path.GetFileName(path);
    }

    private void Time_Commit(object sender, KeyboardFocusChangedEventArgs e) => CommitTime((TextBox)sender);

    private void Time_KeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key is not (Key.Enter or Key.Escape)) return;
        var box = (TextBox)sender;
        if (e.Key == Key.Enter) CommitTime(box);
        else
        {
            box.GetBindingExpression(TextBox.TextProperty)?.UpdateTarget();
            TimeError.Visibility = Visibility.Collapsed;
        }
        e.Handled = true;
    }

    private void CommitTime(TextBox box)
    {
        var binding = box.GetBindingExpression(TextBox.TextProperty);
        bool valid = SettingsModel.NormalizeTime(box.Text, "") != "";
        if (valid) binding?.UpdateSource();
        binding?.UpdateTarget();
        TimeError.Visibility = valid ? Visibility.Collapsed : Visibility.Visible;
    }

    private void ChooseDay_Click(object sender, RoutedEventArgs e)
    {
        if (Model is { } m && PickPicture(m.DayWallpaper) is string path)
        {
            m.DayWallpaper = path;
            Thumbnail(DayPreview, path);
        }
    }

    private void ChooseNight_Click(object sender, RoutedEventArgs e)
    {
        if (Model is { } m && PickPicture(m.NightWallpaper) is string path)
        {
            m.NightWallpaper = path;
            Thumbnail(NightPreview, path);
        }
    }

    // The picture formats Windows takes as a wallpaper.
    private string? PickPicture(string current)
    {
        var dialog = new OpenFileDialog
        {
            Filter = $"{Loc.T("settings.desktop.wallpaper.filter")}|*.jpg;*.jpeg;*.png;*.bmp",
            InitialDirectory = current.Length > 0 ? System.IO.Path.GetDirectoryName(current) : null,
        };
        return dialog.ShowDialog(Window.GetWindow(this)) == true ? dialog.FileName : null;
    }
}
