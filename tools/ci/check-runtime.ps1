# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

# Test the shipped app host against an installed framework and an impossible
# version. Work with four disposable files. Never remove an installed runtime.
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:LAMPWIN_RUNNER_ENVIRONMENT -ne 'github-hosted' -or
    $env:RUNNER_OS -ne 'Windows' -or !$env:RUNNER_TEMP) { throw 'A hosted Windows worker is required.' }
$dir = Join-Path $env:RUNNER_TEMP ("Lampwin runtime " + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $dir
foreach ($suffix in 'exe','dll','deps.json','runtimeconfig.json') {
    Copy-Item -LiteralPath "build/x64/bin/MacWin.Settings.$suffix" -Destination $dir
}
$env:DOTNET_DISABLE_GUI_ERRORS = '1'
function Get-ProbeResult {
    $process = Start-Process -FilePath (Join-Path $dir 'MacWin.Settings.exe') -ArgumentList '--check-runtime' -PassThru -WindowStyle Hidden
    if (!$process.WaitForExit(15000)) { throw 'Desktop runtime probe did not exit' }
    return $process.ExitCode
}
$status = Get-ProbeResult
if ($status -ne 0) { throw "Installed WPF runtime did not load ($status)" }
$path = Join-Path $dir 'MacWin.Settings.runtimeconfig.json'
$runtime = Get-Content -Raw -LiteralPath $path | ConvertFrom-Json
$desktop = $runtime.runtimeOptions.frameworks | Where-Object name -eq 'Microsoft.WindowsDesktop.App'
if ($null -eq $desktop) { throw 'Missing Windows Desktop framework requirement.' }
$desktop.version = '999.0.0'
$runtime | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $path -Encoding utf8
if ((Get-ProbeResult) -eq 0) { throw 'Missing Windows Desktop runtime passed preflight.' }
Write-Output 'WPF loaded with the installed stable runtime and rejected a missing framework.'

# During a manual verification, download the pinned package once. Do not execute it.
if ($env:GITHUB_EVENT_NAME -eq 'workflow_dispatch') {
    $setup = Get-Content -LiteralPath 'installer/MacWin.iss' -Raw
    $url = [regex]::Match($setup, "DesktopRuntimeUrl = '([^']+)';").Groups[1].Value
    $digest = [regex]::Match($setup, "DesktopRuntimeSHA256 = '([a-fA-F0-9]{64})';").Groups[1].Value
    if (!$digest -or $url -notmatch '^https://download\.microsoft\.com/download/[\da-f/-]+/windowsdesktop-runtime-10\.0\.\d+-win-x64\.exe$') {
        throw 'Invalid Windows Desktop runtime pin.'
    }
    $file = Join-Path $dir 'runtime.exe'
    Invoke-WebRequest -Uri $url -OutFile $file -MaximumRetryCount 2
    if ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $digest) { throw 'Runtime checksum mismatch.' }
    $signature = Get-AuthenticodeSignature -LiteralPath $file
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch '(^|, )O=Microsoft Corporation(,|$)') {
        throw "Unexpected Windows Desktop publisher or signature status ($($signature.Status))"
    }
    Write-Output 'Pinned Microsoft runtime passed SHA-256 and Authenticode validation.'
}
