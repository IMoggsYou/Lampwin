// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Windows;
using System.Windows.Controls;

namespace MacWin.Settings.Pages;

public partial class AboutPage : UserControl
{
    public AboutPage()
    {
        InitializeComponent();
        VersionText.Text = BuildChannel.Caption(Loc.F("settings.about.version", Project.Version));
        AuthorText.Content = Loc.F("settings.about.author", Project.Author);
    }

    private void Author_Click(object sender, RoutedEventArgs e) => Check(HostControl.OpenUrl(Project.AuthorUrl));

    private void Repo_Click(object sender, RoutedEventArgs e) => Check(HostControl.OpenUrl(Project.RepoUrl));

    private void Changelog_Click(object sender, RoutedEventArgs e) => Check(HostControl.OpenUrl(Project.ChangelogUrl));

    private void Issues_Click(object sender, RoutedEventArgs e) => Check(HostControl.OpenUrl(Project.IssuesUrl));

    private void License_Click(object sender, RoutedEventArgs e) => Check(HostControl.OpenUrl(Project.LicenseUrl));

    private void OpenLog_Click(object sender, RoutedEventArgs e) => Check(HostControl.Open(HostControl.LogPath));

    private void OpenFolder_Click(object sender, RoutedEventArgs e) => Check(HostControl.Open(SettingsStore.Folder));

    private void Check(bool success)
    {
        if (!success && Window.GetWindow(this) is MainWindow window) window.ShowOperationFailure();
    }
}
