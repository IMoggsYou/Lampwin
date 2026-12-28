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
$profiles = Join-Path $work 'profiles'
$null = New-Item -ItemType Directory -Path $work
$keep = @('Local\privacy\backup.json', 'Local\icons\shortcuts.json', 'Local\icons\library\imported.ico',
          'Roaming\settings.json.bak', 'Roaming\settings.json.previous.damaged', 'Local\unknown.bin',
          'User2\settings.json', 'User2\privacy\backup.json')
$remove = @('Roaming\settings.json','Local\host.log','Local\host.old.log','Local\settings.log')
foreach ($name in $keep + $remove) {
    $file = Join-Path $profiles $name
    $null = [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($file))
    [IO.File]::WriteAllText($file, "fixture-$name")
}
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
#include "$root\installer\FileFlags.iss"
[Files]
$files
[Code]
#include "$root\installer\Maintenance.iss"

procedure Require(Ok: Boolean; Detail: String);
begin
  if not Ok then RaiseException(Detail);
end;

procedure TestFailedStaging(const Original: String);
var
  Hook64, Hook32, Digest64, Digest32, Damaged: String;
  Locked: TFileStream;
begin
  Hook64 := Original + '\MacWinHook64.dll';
  Hook32 := Original + '\MacWinHook32.dll';
  Digest64 := GetSHA256OfFile(Hook64);
  Digest32 := GetSHA256OfFile(Hook32);
  // Reads succeed. The second rename fails while the x86 DLL is open.
  Locked := TFileStream.Create(Hook32, fmOpenRead or fmShareDenyNone);
  try
    Require(not StagePrevious(Original), 'Unexpectedly moved an open DLL');
    Require(RecoveryArmed and Missing(Hook64), 'Did not reach the second rename');
    UndoReplacement;
    Require(not RecoveryFailed and not RecoveryArmed, 'Failed to undo the first rename');
    Require(SameDigest(Hook64, Digest64) and SameDigest(Hook32, Digest32), 'Changed a locked package');
  finally
    Locked.Free;
  end;
  Require(StagePrevious(Original), 'Could not stage after a lock');
  Damaged := RecoveryDir + '\MacWin.Settings.dll';
  Require(SaveStringToFile(Damaged, 'damaged', False), 'Could not damage staged data');
  Require(not RestorePrevious, 'Accepted a corrupt recovery set');
  Require(Missing(Hook64) and Missing(Hook32), 'Partially restored a corrupt set');
  Require(CopyNew(Original + '\MacWin.Settings.dll', Damaged, False), 'Could not repair fixture');
  UndoReplacement;
  Require(not RecoveryFailed and not RecoveryArmed, 'Rollback failed after repair');
  Require(SameDigest(Hook64, Digest64) and SameDigest(Hook32, Digest32), 'Lost a parked DLL');
end;

procedure CurStepChanged(Step: TSetupStep);
var
  I: Integer;
  Original, FileName, Expected: String;
  Old: TArrayOfString;
begin
  if Step <> ssPostInstall then Exit;
  Require(RemovePreferences('$profiles\Roaming', '$profiles\Local'), 'Profile cleanup failed');
  Require(RemovePreferences('$profiles\Roaming', '$profiles\Local'), 'Cleanup was not idempotent');
  Original := ExpandConstant('{app}');
  TestFailedStaging(Original);
  Require(StagePrevious(Original), 'Could not stage installed program');
  Require(RecoveryArmed, 'No previous files collected');
  SetArrayLength(Old, GetArrayLength(OldNames));
  for I := 0 to GetArrayLength(OldNames) - 1 do
    Old[I] := OldNames[I];
  for I := 0 to GetArrayLength(Old) - 1 do
  begin
    if I > 0 then Require(StagePrevious(Original), 'Failed to repeat staging');
    FileName := Original + '\' + Old[I];
    Expected := OldHashes[I];
    Require(SaveStringToFile(FileName, 'interrupted', False), 'Could not truncate ' + Old[I]);
    UndoReplacement;
    Require(not RecoveryFailed and not RecoveryArmed, 'Rollback failed at ' + Old[I]);
    Require(SameDigest(FileName, Expected), 'Incorrect restored bytes for ' + Old[I]);
  end;
  Require(SaveStringToFile('$work\tested.txt', IntToStr(GetArrayLength(Old)), False), 'No receipt');
end;
"@
$script = Join-Path $work 'payload.iss'
Set-Content -LiteralPath $script -Value $fixture -Encoding utf8BOM
& $compiler /Q $script
if ($LASTEXITCODE) { throw 'Cannot compile the recovery fixture.' }
$flags = @('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/SP-')
$process = Start-Process -FilePath (Join-Path $work 'payload.exe') -WindowStyle Hidden -Wait -PassThru -ArgumentList $flags
if ($process.ExitCode) { throw "Payload extraction failed ($($process.ExitCode))." }
foreach ($name in $keep) {
    if ([IO.File]::ReadAllText((Join-Path $profiles $name)) -cne "fixture-$name") { throw "Changed $name" }
}
foreach ($name in $remove) {
    if (Test-Path -LiteralPath (Join-Path $profiles $name)) { throw "Unexpected leftover $name" }
}

function Get-PayloadManifest([string]$Directory) {
    $result = [ordered]@{}
    foreach ($item in Get-ChildItem -LiteralPath $Directory -File -Recurse -Force | Sort-Object FullName) {
        $relative = [IO.Path]::GetRelativePath($Directory, $item.FullName)
        $result[$relative] = (Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256).Hash
    }
    return $result
}

$original = Get-PayloadManifest $live
$tested = [int](Get-Content -Raw -LiteralPath (Join-Path $work 'tested.txt'))
if ($tested -ne $original.Count) { throw "Only $tested of $($original.Count) files covered by Inno recovery." }
Write-Output "Inno restored $tested interrupted files and preserved $($keep.Count) protected profile files."
Write-Output 'Inno rolled back a locked second DLL and rejected corrupt recovery data before restoring any file.'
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
