# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin
param(
    [string]$Bin = 'build/x64/bin',
    [string]$Output = 'build/snapshots',
    [switch]$ScaleMatrix,
    [switch]$Media,
    [switch]$VerifyOnly
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$pages = @(0..10 | ForEach-Object { "page$_.png" }) + @(0..3 | ForEach-Object { "genie$_.png" }) +
         @('welcome.png', 'update.png', 'update-notes.png')
$manifest = [Collections.Generic.List[object]]::new()

function Test-SnapshotGroup([string]$Name, [string]$Command, [string]$Language, [string[]]$Files, [switch]$Dark) {
    $scales = $ScaleMatrix -and $Name -in 'settings-en','settings-pl'
    $folder = [IO.Path]::GetFullPath((Join-Path $Output $Name))
    if (!$VerifyOnly) {
        # A previous build must never supply missing images for this run.
        if (Test-Path -LiteralPath $folder) { throw "Choose a fresh snapshot directory. Already exists at $folder" }
        $exe = if ($Command -in '--snapshot','--record-preview') { 'MacWin.Settings.exe' } else { 'MacWin.exe' }
        $arguments = @($Command, ('"{0}"' -f $folder), '--lang', $Language)
        if ($Command -eq '--record-preview') { $arguments += @('--style', $Name) }
        if ($Command -eq '--snapshot' -and $scales) { $arguments += '--snapshot-scales' }
        if ($Dark) { $arguments += @('--theme', 'dark') }
        elseif ($Command -ne '--island-snapshot') { $arguments += @('--theme', 'light') }
        $process = Start-Process (Join-Path $Bin $exe) -ArgumentList $arguments -WindowStyle Hidden -Wait -PassThru
        if ($process.ExitCode -ne 0) { throw "$Name failed with exit code $($process.ExitCode)" }
    }
    foreach ($file in $Files) {
        if (!(Test-Path -LiteralPath (Join-Path $folder $file) -PathType Leaf)) { throw "Missing $Name/$file" }
    }
    if ($Command -eq '--snapshot') {
        $index = Get-Content -LiteralPath (Join-Path $folder 'pages.json') -Raw | ConvertFrom-Json
        $names = @($index.PSObject.Properties | ForEach-Object { $_.Value })
        if (@($names | Sort-Object -Unique).Count -ne $names.Count) { throw 'Duplicate settings screenshot' }
        foreach ($id in 'animations','corners','widgets','island','desktop','icons','general','exclusions','privacy','tweaks','about') {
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
            for ($y = 1; $y -lt $image.Height; $y += 13) {
                for ($x = 1; $x -lt $image.Width; $x += 13) {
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

Test-SnapshotGroup settings-en --snapshot en $pages
Test-SnapshotGroup settings-pl --snapshot pl $pages -Dark
Test-SnapshotGroup widgets-light --widget-snapshot en @('widgets.png')
Test-SnapshotGroup widgets-dark --widget-snapshot pl @('widgets.png') -Dark
Test-SnapshotGroup island --island-snapshot en @('island.png', 'island-motion.png')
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
    $loop = @(0..206 | ForEach-Object { 'frame{0:0000}.png' -f $_ })
    Test-SnapshotGroup modern --record-preview en $loop
    $motion = @($manifest | Where-Object { $_.path.StartsWith('modern/') })
    if ($motion.Count -ne $loop.Count -or @($motion.sha256 | Sort-Object -Unique).Count -lt 20) {
        throw 'Missing or static genie preview'
    }
}
if (!$VerifyOnly) { $manifest | ConvertTo-Json | Set-Content (Join-Path $Output 'manifest.json') -Encoding utf8 }
Write-Output "Validated $($manifest.Count) PNGs."
