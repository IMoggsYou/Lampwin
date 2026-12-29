# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

# Compare the unsigned output before the signing service adds a timestamp.
# Keep the first installation package untouched, including on failure.
param([string]$Bin = 'build/x64/bin', [string]$Installer = 'build/installer')
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$original = (Resolve-Path -LiteralPath $Bin).Path
$version = (Get-Content -Raw -LiteralPath 'VERSION').Trim()
$setup = "MacWinSetup-$version.exe"
$work = Join-Path (Get-Location).Path ('build/repro-' + [guid]::NewGuid().ToString('N'))
$repeat = Join-Path $work 'x64/bin'
$dest = Join-Path $work 'installer'
$null = New-Item -ItemType Directory -Path $dest
foreach ($arch in 'x64','x86') {
    $out = Join-Path $work $arch
    cmake --preset $arch -B $out "-DMACWIN_BIN_DIR:PATH=$repeat"
    if ($LASTEXITCODE) { throw "Cannot configure $arch." }
    $targets = if ($arch -eq 'x64') { 'MacWin','MacWinTestWindow','MacWinSettings' }
               else { 'MacWinHook','MacWinHelper32','MacWinTestWindow32' }
    cmake --build $out --target @targets
    if ($LASTEXITCODE) { throw "Cannot rebuild $arch." }
}
$iscc = Get-Command ISCC.exe -ErrorAction SilentlyContinue
$compiler = if ($iscc) { $iscc.Source } else { 'C:\Program Files (x86)\Inno Setup 6\ISCC.exe' }
& $compiler /Q "/DAppVersion=$version" "/DBin=$repeat" "/O$dest" installer/MacWin.iss
if ($LASTEXITCODE) { throw 'Cannot rebuild installer.' }

function Compare-LampwinFile([string]$First, [string]$Second, [string]$Name) {
    $a = (Get-FileHash -LiteralPath (Join-Path $First $Name) -Algorithm SHA256).Hash
    $b = (Get-FileHash -LiteralPath (Join-Path $Second $Name) -Algorithm SHA256).Hash
    if ($a -cne $b) { throw "Non-reproducible $Name ($a and $b)." }
    Write-Output "Identical $Name $a"
}

foreach ($name in 'MacWin.exe','MacWinHook64.dll','MacWinHook32.dll','MacWinHelper32.exe',
                 'MacWinTestWindow.exe','MacWinTestWindow32.exe','MacWin.Settings.exe',
                 'MacWin.Settings.dll','MacWin.Settings.runtimeconfig.json','MacWin.Settings.deps.json') {
    Compare-LampwinFile $original $repeat $name
}
Compare-LampwinFile $Installer $dest $setup
Write-Output 'Rebuild matched all ten application files and the unsigned installer.'
