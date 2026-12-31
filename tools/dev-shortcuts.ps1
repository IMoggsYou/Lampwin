# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

# Local build artifacts only. Never change the Start menu, desktop or autostart.
param([string]$Build = (Join-Path $PSScriptRoot '..\build\x64-dev'))
$ErrorActionPreference = 'Stop'
$directory = (Resolve-Path -LiteralPath $Build).Path
$cache = Join-Path $directory 'CMakeCache.txt'
if (!(Select-String -Quiet -LiteralPath $cache -Pattern '^MACWIN_DEV_NAMES:BOOL=ON$')) {
    throw 'Select the x64-dev build directory.'
}
$bin = Join-Path $directory 'bin'
foreach ($file in 'MacWin.exe','MacWin.Settings.exe','MacWinHook64.dll','MacWinHook32.dll','MacWinHelper32.exe') {
    if (!(Test-Path -LiteralPath (Join-Path $bin $file) -PathType Leaf)) { throw "Missing $file" }
}
$editor = Join-Path $bin 'MacWin.Settings.exe'
$shell = New-Object -ComObject WScript.Shell
foreach ($entry in @(
    @{Name='Lampwin Dev'; Argument='--activate'},
    @{Name='Lampwin Release'; Argument='--installed'}
)) {
    $path = Join-Path $directory ($entry.Name + '.lnk')
    $link = $shell.CreateShortcut($path)
    $link.TargetPath = $editor
    $link.WorkingDirectory = $bin
    $link.Arguments = $entry.Argument
    $link.IconLocation = "$editor,0"
    $link.Save()
    $saved = $shell.CreateShortcut($path)
    if ($saved.TargetPath -ne $editor -or $saved.Arguments -ne $entry.Argument) {
        throw "Shortcut verification failed for $path"
    }
    Write-Output $path
}
