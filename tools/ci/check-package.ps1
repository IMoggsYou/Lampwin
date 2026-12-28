# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

# Check the actual PE files without loading any program or DLL.
param([string]$Bin = 'build/x64/bin', [string]$Installer = 'build/installer')
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$version = (Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../../VERSION')).Trim()
if ($version -notmatch '^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$') { throw 'Invalid VERSION.' }

function Test-LampwinBinary([string]$Path, [int]$Machine) {
    $file = Get-Item -LiteralPath $Path
    $info = $file.VersionInfo
    $parts = $info.FileMajorPart, $info.FileMinorPart, $info.FileBuildPart, $info.FilePrivatePart
    if (($parts -join '.') -ne "$version.0" -or $info.ProductVersion.Split('+')[0].Trim() -ne $version -or
        $info.ProductName.Trim() -cne 'Lampwin' -or $info.CompanyName.Trim() -cne 'IMoggsYou') {
        throw "$Path does not identify Lampwin $version by IMoggsYou."
    }
    # The Inno loader may be x86 even on an x64-only installation.
    if (!$Machine) { return }
    $reader = [IO.BinaryReader]::new($file.OpenRead())
    try {
        $reader.BaseStream.Position = 60
        $reader.BaseStream.Position = $reader.ReadUInt32()
        if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne $Machine) {
            throw "$Path has the wrong Windows machine type."
        }
    } finally { $reader.Dispose() }
}

foreach ($name in 'MacWin.exe','MacWinHook64.dll','MacWin.Settings.exe','MacWin.Settings.dll','MacWinTestWindow.exe') {
    Test-LampwinBinary (Join-Path $Bin $name) 0x8664
}
foreach ($name in 'MacWinHelper32.exe','MacWinHook32.dll','MacWinTestWindow32.exe') {
    Test-LampwinBinary (Join-Path $Bin $name) 0x14c
}
Test-LampwinBinary (Join-Path $Installer "MacWinSetup-$version.exe") 0
Write-Output "Verified Lampwin $version metadata on nine binaries and machine types on all eight application files."
