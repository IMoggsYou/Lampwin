// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.ComponentModel;
using System.Windows;
using System.Windows.Controls;
using MacWin.Settings.Controls;

namespace MacWin.Settings.Pages;

public partial class CornersPage : UserControl
{
    private SettingsModel? _model;

    public CornersPage()
    {
        InitializeComponent();
        DataContextChanged += (_, _) =>
        {
            if (_model is not null) _model.PropertyChanged -= Model_PropertyChanged;
            _model = DataContext as SettingsModel;
            if (_model is not null) _model.PropertyChanged += Model_PropertyChanged;
            UpdatePreview();
        };
        Unloaded += (_, _) =>
        {
            if (_model is not null) _model.PropertyChanged -= Model_PropertyChanged;
        };
        Loaded += (_, _) =>
        {
            if (_model is not null)
            {
                _model.PropertyChanged -= Model_PropertyChanged;
                _model.PropertyChanged += Model_PropertyChanged;
            }
            UpdatePreview();
        };
    }

    private void Model_PropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName is nameof(SettingsModel.CornerRadius) or nameof(SettingsModel.CornerSmoothing)
            or nameof(SettingsModel.WindowBorders)) UpdatePreview();
    }

    private void Preview_SizeChanged(object sender, SizeChangedEventArgs e) => UpdatePreview();

    // A window in the middle of the preview, with the chosen corners, title bar and shadow.
    private void UpdatePreview()
    {
        double w = PreviewBackdrop.ActualWidth, h = PreviewBackdrop.ActualHeight;
        if (w <= 0 || h <= 0 || _model is null) return;
        Reference.Clip = ReferenceLine.Data = Squircle.Create(w, h, 8, 0);
        PreviewWindow.Clip = PreviewLine.Data = Squircle.Create(w, h, _model.CornerRadius, _model.CornerSmoothing / 100);
        PreviewLine.StrokeThickness = _model.WindowBorders ? 1 : 0;
        // The comparison runs left to right. End the Arabic unit before the percentage.
        string separator = Loc.IsRightToLeft ? "\u200e  ·  " : "  ·  ";
        Profile.Text = Project.Name + "  ·  " + Loc.F("settings.unit.px", _model.CornerRadius) +
                       separator + _model.CornerSmoothing + "%";
    }
}
