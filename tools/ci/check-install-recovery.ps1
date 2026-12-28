# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

# Establish a file-level recovery baseline in a disposable Windows VM. Package
# exactly the shipping [Files] entries, without running any host or scheduled task.
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:LAMPWIN_RUNNER_ENVIRONMENT -ne 'github-hosted' -or
    $env:RUNNER_OS -ne 'Windows' -or !$env:RUNNER_TEMP) {
    throw 'This test requires a GitHub-hosted Windows runner.'
}
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$work = Join-Path $env:RUNNER_TEMP ("Lampwin recovery " + [guid]::NewGuid().ToString('N'))
$live = Join-Path $work 'installed'
$backup = Join-Path $work 'previous'
$null = New-Item -ItemType Directory -Path $work
$iscc = Get-Command ISCC.exe -ErrorAction SilentlyContinue
$compiler = if ($iscc) { $iscc.Source } else { 'C:\Program Files (x86)\Inno Setup 6\ISCC.exe' }
$source = Get-Content -Raw -LiteralPath (Join-Path $root 'installer/MacWin.iss')
$files = [regex]::Match($source, '(?ms)^\[Files\]\s*(.*?)^\[').Groups[1].Value
if (!$files -or $files -match '(?im)^[ \t]*(?!;|Source:|\s*$)\S') { throw 'Review the installer payload declaration.' }
$files = $files.Replace('{#Bin}', "$root\build\x64\bin").Replace('Source: "..\', 'Source: "' + $root + '\')
$fixture = @"
[Setup]
AppName=Lampwin file recovery fixture
AppVersion=1.0
PrivilegesRequired=lowest
ArchitecturesInstallIn64BitMode=x64compatible
DefaultDirName=$live
Uninstallable=no
CreateUninstallRegKey=no
CloseApplications=no
RestartApplications=no
OutputDir=$work
OutputBaseFilename=payload
[Files]
$files
"@
$script = Join-Path $work 'payload.iss'
Set-Content -LiteralPath $script -Value $fixture -Encoding utf8BOM
& $compiler /Q $script
if ($LASTEXITCODE) { throw 'Cannot compile the recovery fixture.' }
$flags = @('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/SP-')
$process = Start-Process -FilePath (Join-Path $work 'payload.exe') -WindowStyle Hidden -Wait -PassThru -ArgumentList $flags
if ($process.ExitCode) { throw "Payload extraction failed ($($process.ExitCode))." }

function Get-PayloadManifest([string]$Directory) {
    $result = [ordered]@{}
    foreach ($item in Get-ChildItem -LiteralPath $Directory -File -Recurse -Force | Sort-Object FullName) {
        $relative = [IO.Path]::GetRelativePath($Directory, $item.FullName)
        $result[$relative] = (Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256).Hash
    }
    return $result
}

$original = Get-PayloadManifest $live
foreach ($file in 'MacWin.exe','MacWin.Settings.exe','MacWin.Settings.dll','MacWin.Settings.deps.json',
                 'MacWin.Settings.runtimeconfig.json','MacWinHook64.dll','MacWinHook32.dll',
                 'MacWinHelper32.exe','MacWinTestWindow.exe','LICENSE.txt','NOTICE.txt') {
    if (!$original.Contains($file)) { throw "Incomplete initial package. Missing $file" }
}
$expected = ConvertTo-Json -Compress -InputObject $original
Copy-Item -LiteralPath $live -Destination $backup -Recurse
if ((ConvertTo-Json -Compress -InputObject (Get-PayloadManifest $backup)) -cne $expected) {
    throw 'The previous package could not be verified before replacement.'
}

# Each pass interrupts a longer prefix of the actual payload. Use both a
# missing file (rename) and a truncated file (incomplete copy).
$names = @($original.Keys)
for ($cut = 1; $cut -le $names.Count; ++$cut) {
    for ($i = 0; $i -lt $cut; ++$i) {
        $target = Join-Path $live $names[$i]
        if ($i % 2) { [IO.File]::WriteAllBytes($target, [byte[]](42,43)) }
        else { Remove-Item -LiteralPath $target }
    }
    $partial = Get-PayloadManifest $live
    foreach ($name in $names) {
        if ($partial[$name] -ceq $original[$name]) { continue }
        $saved = Join-Path $backup $name
        if ((Get-FileHash -LiteralPath $saved -Algorithm SHA256).Hash -cne $original[$name]) {
            throw "Recovery copy of $name changed."
        }
        Copy-Item -LiteralPath $saved -Destination (Join-Path $live $name) -Force
    }
    if ((ConvertTo-Json -Compress -InputObject (Get-PayloadManifest $live)) -cne $expected) {
        throw "Incomplete recovery at boundary $cut."
    }
}
Write-Output "Verified $($names.Count) installed files after each of $($names.Count) interrupted replacements."
