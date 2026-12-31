# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin
param(
    [string]$Bin = 'build/x64/bin',
    [string]$Output = 'build/snapshots',
    [switch]$ScaleMatrix,
    [switch]$Media,
    [switch]$SettingsOnly,
    [switch]$PreviewOnly,
    [switch]$Review,
    [switch]$VerifyOnly
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$pages = @(0..10 | ForEach-Object { "page$_.png" }) + @(0..3 | ForEach-Object { "genie$_.png" }) +
         @('welcome.png', 'update.png', 'update-notes.png')
$manifest = [Collections.Generic.List[object]]::new()

function Test-SnapshotGroup([string]$Name, [string]$Command, [string]$Language, [string[]]$Files, [switch]$Dark) {
    $scales = $ScaleMatrix -and $Name -in 'settings-en','settings-pl','settings-pl-light','en-dark'
    $reviewPage = $Review -or ($Media -and $Name -eq 'en-dark')
    $folder = [IO.Path]::GetFullPath((Join-Path $Output $Name))
    if (!$VerifyOnly) {
        # A previous build must never supply missing images for this run.
        if (Test-Path -LiteralPath $folder) { throw "Choose a fresh snapshot directory. Already exists at $folder" }
        $exe = if ($Command -in '--snapshot','--record-preview') { 'MacWin.Settings.exe' } else { 'MacWin.exe' }
        $arguments = @($Command, ('"{0}"' -f $folder), '--lang', $Language)
        if ($Command -eq '--record-preview') { $arguments += @('--style', $Name) }
        if ($Command -eq '--snapshot' -and $scales) { $arguments += '--snapshot-scales' }
        if ($Command -eq '--snapshot' -and $reviewPage) { $arguments += '--snapshot-review' }
        if ($Dark) { $arguments += @('--theme', 'dark') }
        elseif ($Command -ne '--island-snapshot') { $arguments += @('--theme', 'light') }
        $process = Start-Process (Join-Path $Bin $exe) -ArgumentList $arguments -WindowStyle Hidden -Wait -PassThru
        if ($process.ExitCode -ne 0) { throw "$Name failed with exit code $($process.ExitCode)" }
    }
    foreach ($file in $Files) {
        if (!(Test-Path -LiteralPath (Join-Path $folder $file) -PathType Leaf)) { throw "Missing $Name/$file" }
    }
    if ($Command -eq '--snapshot') {
        $ids = 'animations','corners','widgets','island','desktop','icons','general','exclusions','privacy','tweaks','about'
        if ($reviewPage) {
            $cases = @('rules.png','privacy-draft.png','tweaks-draft.png','gallery.png','search.png','welcome-error.png',
                       'icon-review.png','compact-welcome.png','compact-update.png','layout.txt','review-ok.txt')
            foreach ($case in $cases) {
                if (!(Test-Path -LiteralPath (Join-Path $folder $case) -PathType Leaf)) { throw "Missing $Name/$case" }
            }
            $layout = @(Get-Content -LiteralPath (Join-Path $folder 'layout.txt'))
            foreach ($id in $ids) {
                if (!(Test-Path -LiteralPath (Join-Path $folder "compact-$id.png") -PathType Leaf)) {
                    throw "Missing compact page $Name/$id"
                }
                foreach ($size in '880x640','740x480') {
                    if (@($layout -match "^$id $size rows=[0-9]+ scroll=").Count -ne 1) {
                        throw "Missing or duplicate layout check for $Name/$id at $size"
                    }
                }
            }
        }
        $frames = @(0..3 | ForEach-Object {
            (Get-FileHash -LiteralPath (Join-Path $folder "genie$_.png") -Algorithm SHA256).Hash
        })
        if (@($frames | Sort-Object -Unique).Count -ne 4) { throw "Repeated genie preview frames in $Name" }
        $index = Get-Content -LiteralPath (Join-Path $folder 'pages.json') -Raw | ConvertFrom-Json
        $names = @($index.PSObject.Properties | ForEach-Object { $_.Value })
        if (@($names | Sort-Object -Unique).Count -ne $names.Count) { throw 'Duplicate settings screenshot' }
        foreach ($id in $ids) {
            if ($index.$id -notmatch '^page[0-9]+\.png$' -or
                !(Test-Path -LiteralPath (Join-Path $folder $index.$id) -PathType Leaf)) { throw "Missing page $id" }
            if ($scales) {
                foreach ($scale in 100,125,150,175,200) {
                    $shot = Join-Path $folder "scale-$scale-$($index.$id)"
                    if (!(Test-Path -LiteralPath $shot -PathType Leaf)) { throw "Missing scaled page $shot" }
                }
            }
        }
    }
    foreach ($file in Get-ChildItem -LiteralPath $folder -Filter '*.png' -File) {
        $image = [Drawing.Bitmap]::new($file.FullName)
        try {
            if ($image.RawFormat.Guid -ne [Drawing.Imaging.ImageFormat]::Png.Guid -or
                $image.Width -lt 640 -or $image.Height -lt 400) { throw "Invalid PNG $file" }
            if ($file.Name -match '^scale-(\d+)-page\d+\.png$') {
                $factor = [int]$Matches[1] / 100.0
                if ($image.Width -ne [Math]::Round(880 * $factor) -or $image.Height -ne [Math]::Round(640 * $factor)) {
                    throw "Wrong scale for $file ($($image.Width) x $($image.Height))"
                }
            }
            # Sample the interior too. Empty renders can have a valid header and a large file size.
            $colors = [Collections.Generic.HashSet[int]]::new()
            for ($y = 1; $y -lt $image.Height -and $colors.Count -lt 8; $y += 13) {
                for ($x = 1; $x -lt $image.Width -and $colors.Count -lt 8; $x += 13) {
                    $pixel = $image.GetPixel($x, $y)
                    if ($pixel.A -gt 0) { [void]$colors.Add($pixel.ToArgb()) }
                }
            }
            if ($colors.Count -lt 8) { throw "Blank or incomplete render $file" }
            $manifest.Add([ordered]@{ path = "$Name/$($file.Name)"; width = $image.Width; height = $image.Height
                sha256 = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash })
        } finally { $image.Dispose() }
    }
    Write-Output "Validated $Name"
}

function Test-PreviewLoop([string]$Style) {
    $files = @(0..206 | ForEach-Object { 'frame{0:0000}.png' -f $_ })
    Test-SnapshotGroup $Style --record-preview en $files
    $loop = @($manifest | Where-Object { $_.path.StartsWith("$Style/") } | Sort-Object { $_.path })
    if ($loop.Count -ne $files.Count) { throw "Incomplete $Style preview" }

    # The recorder samples a 600 ms transition at 30 Hz and retraces it on restore.
    # Ignore holds at the ends. Scale reaches a fully invisible window slightly earlier.
    $steps = [Collections.Generic.List[string]]::new()
    foreach ($frame in $loop) {
        if (!$steps.Count -or $steps[-1] -ne $frame.sha256) { $steps.Add($frame.sha256) }
    }
    # Alpha quantization can hide the last one to three scale frames depending
    # on the theme. Require every earlier sample and the same path in reverse.
    $span = @($loop[37..55].sha256 | Sort-Object -Unique).Count - 1
    $minimum = if ($Style -eq 'scale') { 15 } else { 18 }
    if ($span -lt $minimum -or $steps.Count -ne 4 * $span + 1 -or
        @($steps[0..$span] | Sort-Object -Unique).Count -ne $span + 1 -or
        $steps[0] -ne $loop[37].sha256 -or $steps[$span] -ne $loop[55].sha256 -or
        $steps[0] -ne $loop[96].sha256 -or $steps[$span] -ne $loop[151].sha256) {
        throw "Missing or repeated $Style motion steps"
    }
    for ($i = 0; $i -lt $steps.Count; $i++) {
        $offset = $i % (2 * $span)
        $expected = [Math]::Min($offset, 2 * $span - $offset)
        if ($steps[$i] -ne $steps[$expected]) { throw "Broken $Style return or second loop at step $i" }
    }
    if ($loop[46].sha256 -in $midpoints) { throw "Duplicate motion for $Style" }
    $midpoints.Add($loop[46].sha256)
}

$midpoints = [Collections.Generic.List[string]]::new()
if ($PreviewOnly -and ($Media -or $SettingsOnly -or $ScaleMatrix -or $Review)) {
    throw 'PreviewOnly accepts only Bin, Output and VerifyOnly.'
}
if (!$PreviewOnly) {
    Test-SnapshotGroup settings-en --snapshot en $pages
    Test-SnapshotGroup settings-pl --snapshot pl $pages -Dark
    if ($ScaleMatrix) {
        Test-SnapshotGroup settings-pl-light --snapshot pl $pages
        if (-not $Media) { Test-SnapshotGroup en-dark --snapshot en $pages -Dark }
    }
    if ($SettingsOnly) {
        if ($Media) { throw 'Media and SettingsOnly cannot be combined.' }
        if (!$VerifyOnly) { $manifest | ConvertTo-Json | Set-Content (Join-Path $Output 'manifest.json') -Encoding utf8 }
        Write-Output "Validated $($manifest.Count) settings PNGs."
        return
    }
    Test-SnapshotGroup widgets-light --widget-snapshot en @('widgets.png')
    Test-SnapshotGroup widgets-dark --widget-snapshot pl @('widgets.png') -Dark
    Test-SnapshotGroup island --island-snapshot en @('island.png', 'island-motion.png')
} else {
    foreach ($name in 'modern','classic','scale') { Test-PreviewLoop $name }
}
$frames = @(0..29 | ForEach-Object { 'frame{0:0000}.png' -f $_ })
foreach ($style in 'shatter','fragments') {
    Test-SnapshotGroup $style --record-preview en $frames -Dark
    # The entries are ordered dictionaries. Sort by their path values explicitly.
    $series = @($manifest | Where-Object { $_.path.StartsWith("$style/") } | Sort-Object { $_.path })
    if ($series.Count -ne 30 -or @($series.sha256 | Sort-Object -Unique).Count -lt 15) {
        throw "Incomplete or static $style animation"
    }
    if ($series[0].sha256 -ne $series[1].sha256 -or $series[28].sha256 -ne $series[29].sha256 -or
        $series[1].sha256 -eq $series[29].sha256) { throw "Unstable $style endpoints" }
    if ($style -eq 'shatter') { $firstStyle = $series }
    elseif ($series[29].sha256 -ne $firstStyle[29].sha256 -or $series[13].sha256 -eq $firstStyle[13].sha256) {
        throw 'Shard previews must have distinct motion and finish on the same clear background'
    }
}
if ($Media) {
    # Use the same binary as the tested pages. The language sheet has a fixed layout.
    Test-SnapshotGroup en-dark --snapshot en $pages -Dark
    foreach ($lang in 'ja','ar','hi','pl') {
        Test-SnapshotGroup $lang --snapshot $lang $pages
    }
    Test-PreviewLoop modern
}
if (!$VerifyOnly) { $manifest | ConvertTo-Json | Set-Content (Join-Path $Output 'manifest.json') -Encoding utf8 }
Write-Output "Validated $($manifest.Count) PNGs."
