// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

// Shared with the disposable Inno Setup fixture. Only paths collected by this
// process are eligible for restore. Never replay a file list from a previous run.
const
  AttrDirectory = $0010;
  AttrReparse = $0400;
  AttrMissing = $FFFFFFFF;
  ReplaceExisting = 1;
  DeleteOnBoot = 4;
  WriteThrough = 8;

var
  LiveDir, RecoveryDir: String;
  OldNames, OldHashes, SubDirs: TArrayOfString;
  RecoveryArmed, RecoveryFailed: Boolean;

function Attributes(Path: String): Cardinal;
  external 'GetFileAttributesW@kernel32.dll stdcall';
function CopyNew(Source, Dest: String; FailIfExists: LongBool): Boolean;
  external 'CopyFileW@kernel32.dll stdcall';
function MoveReplacing(Source, Dest: String; Flags: Cardinal): Boolean;
  external 'MoveFileExW@kernel32.dll stdcall';
function DeleteLater(Source: String; Dest: Cardinal; Flags: Cardinal): Boolean;
  external 'MoveFileExW@kernel32.dll stdcall';

function PlainDir(const Path: String): Boolean;
begin
  Result := (Attributes(Path) and (AttrDirectory or AttrReparse)) = AttrDirectory;
end;

function PlainFile(const Path: String): Boolean;
begin
  Result := (Attributes(Path) and (AttrDirectory or AttrReparse)) = 0;
end;

function Missing(const Path: String): Boolean;
var
  ErrorCode: Integer;
begin
  Result := Attributes(Path) = AttrMissing;
  if Result then
  begin
    ErrorCode := DLLGetLastError;
    Result := (ErrorCode = 2) or (ErrorCode = 3);
  end;
end;

// Only an explicit confirmation from the verified profile may call this.
// Unknown files, imported icons, backups, logs of updates and crash reports stay.
function RemoveOne(const Root, Name: String): Boolean;
var
  Path: String;
begin
  Path := Root + '\' + Name;
  Result := Missing(Root);
  if Result or not PlainDir(Root) then Exit;
  Result := Missing(Path);
  if (not Result) and PlainFile(Path) then Result := DeleteFile(Path);
end;

function RemovePreferences(const Roaming, Local: String): Boolean;
begin
  Result := RemoveOne(Roaming, 'settings.json');
  if not RemoveOne(Local, 'host.log') then Result := False;
  if not RemoveOne(Local, 'host.old.log') then Result := False;
  if not RemoveOne(Local, 'settings.log') then Result := False;
end;

function SameDigest(const Path, Expected: String): Boolean;
begin
  Result := False;
  try
    if PlainFile(Path) then Result := CompareText(GetSHA256OfFile(Path), Expected) = 0;
  except
    Log('Cannot verify ' + Path + ' - ' + GetExceptionMessage);
  end;
end;

function SavePrevious(const Name: String): Boolean;
var
  N: Integer;
  Source, Dest, Digest: String;
begin
  Source := LiveDir + '\' + Name;
  Dest := RecoveryDir + '\' + Name;
  Result := Missing(Source);
  if Result or not PlainFile(Source) then Exit;
  Digest := GetSHA256OfFile(Source);
  if not CopyNew(Source, Dest, True) then Exit;
  N := GetArrayLength(OldNames);
  SetArrayLength(OldNames, N + 1);
  SetArrayLength(OldHashes, N + 1);
  OldNames[N] := Name;
  OldHashes[N] := Digest;
  Result := SameDigest(Dest, Digest);
end;

function SaveIcons(const Relative: String; Depth: Integer): Boolean;
var
  N: Integer;
  Path, Child: String;
  Entry: TFindRec;
begin
  Path := LiveDir + '\' + Relative;
  Result := Missing(Path);
  if Result or (Depth > 12) or not PlainDir(Path) then Exit;
  if not CreateDir(RecoveryDir + '\' + Relative) then Exit;
  N := GetArrayLength(SubDirs);
  SetArrayLength(SubDirs, N + 1);
  SubDirs[N] := Relative;
  if not FindFirst(Path + '\*', Entry) then Exit;
  try
    repeat
      if (Entry.Name <> '.') and (Entry.Name <> '..') then
      begin
        Child := Relative + '\' + Entry.Name;
        if (Entry.Attributes and AttrDirectory) <> 0 then
        begin
          if not SaveIcons(Child, Depth + 1) then Exit;
        end
        else if not SavePrevious(Child) then Exit;
      end;
    until not FindNext(Entry);
  finally
    FindClose(Entry);
  end;
  Result := True;
end;

// Keep the mapped DLL alive under another name until Setup has decided
// whether to commit. A failed second rename must restore the first DLL.
function ParkHook(const Name: String): Boolean;
var
  Path: String;
begin
  Path := LiveDir + '\' + Name;
  Result := Missing(Path);
  if not Result then
    Result := PlainFile(Path) and RenameFile(Path, RecoveryDir + '\' + Name + '.mapped');
end;

function StagePrevious(const Dir: String): Boolean;
var
  Lines: TArrayOfString;
  I: Integer;
begin
  Result := False;
  if RecoveryFailed or RecoveryArmed then Exit;
  LiveDir := Dir;
  if Missing(Dir) then
  begin
    Result := True;
    Exit;
  end;
  if not PlainDir(Dir) then Exit;
  if Missing(Dir + '\MacWin.exe') and Missing(Dir + '\MacWinHook64.dll') and
     Missing(Dir + '\MacWinHook32.dll') then
  begin
    Result := True;
    Exit;
  end;
  RecoveryDir := Dir + '\Lampwin-recovery-' + GetDateTimeString('yyyymmddhhnnss', #0, #0);
  if not CreateDir(RecoveryDir) then
  begin
    RecoveryDir := '';
    Exit;
  end;
  Log('Preserving previous files in ' + RecoveryDir);
  if not SavePrevious('MacWin.exe') then Exit;
  if not SavePrevious('MacWinHook64.dll') then Exit;
  if not SavePrevious('MacWinHook32.dll') then Exit;
  if not SavePrevious('MacWinHelper32.exe') then Exit;
  if not SavePrevious('MacWin.Settings.exe') then Exit;
  if not SavePrevious('MacWin.Settings.dll') then Exit;
  if not SavePrevious('MacWin.Settings.runtimeconfig.json') then Exit;
  if not SavePrevious('MacWin.Settings.deps.json') then Exit;
  if not SavePrevious('MacWinTestWindow.exe') then Exit;
  if not SavePrevious('LICENSE.txt') then Exit;
  if not SavePrevious('NOTICE.txt') then Exit;
  if not SavePrevious('THIRD_PARTY_NOTICES.md') then Exit;
  if not SavePrevious('MinHook-LICENSE.txt') then Exit;
  if not SaveIcons('app-icons', 0) then Exit;
  SetArrayLength(Lines, GetArrayLength(OldNames));
  for I := 0 to GetArrayLength(OldNames) - 1 do
    Lines[I] := OldHashes[I] + '  ' + OldNames[I];
  if not SaveStringsToUTF8File(RecoveryDir + '\SHA256SUMS.txt', Lines, False) then Exit;
  RecoveryArmed := True;
  if not ParkHook('MacWinHook64.dll') then Exit;
  Result := ParkHook('MacWinHook32.dll');
end;

function RestorePrevious: Boolean;
var
  I: Integer;
  Dest, Source, Staged: String;
begin
  Result := True;
  if not RecoveryArmed then Exit;
  // Validate the entire recovery set before restoring even one file.
  for I := 0 to GetArrayLength(OldNames) - 1 do
    if not SameDigest(RecoveryDir + '\' + OldNames[I], OldHashes[I]) then
    begin
      Result := False;
      Exit;
    end;
  // Restore the host last. Retain the verified source if anything fails.
  for I := GetArrayLength(OldNames) - 1 downto 0 do
  begin
    Dest := LiveDir + '\' + OldNames[I];
    if not SameDigest(Dest, OldHashes[I]) then
    begin
      Source := RecoveryDir + '\' + OldNames[I];
      Staged := Source + '.restore';
      if not PlainDir(ExtractFileDir(Dest)) or (not Missing(Dest) and not PlainFile(Dest)) or
         not CopyNew(Source, Staged, True) or not SameDigest(Staged, OldHashes[I]) or
         not MoveReplacing(Staged, Dest, ReplaceExisting or WriteThrough) or
         not SameDigest(Dest, OldHashes[I]) then
      begin
        Result := False;
        Exit;
      end;
    end;
  end;
end;

procedure DiscardRecovery;
var
  I: Integer;
  Path: String;
begin
  RecoveryArmed := False;
  if RecoveryDir = '' then Exit;
  for I := 0 to GetArrayLength(OldNames) - 1 do
  begin
    Path := RecoveryDir + '\' + OldNames[I];
    DeleteFile(Path);
    if (OldNames[I] = 'MacWinHook32.dll') or (OldNames[I] = 'MacWinHook64.dll') then
    begin
      Path := Path + '.mapped';
      if PlainFile(Path) and not DeleteFile(Path) then
        if not DeleteLater(Path, 0, DeleteOnBoot) then Log('Retained mapped DLL ' + Path);
    end;
  end;
  DeleteFile(RecoveryDir + '\SHA256SUMS.txt');
  for I := GetArrayLength(SubDirs) - 1 downto 0 do RemoveDir(RecoveryDir + '\' + SubDirs[I]);
  if not RemoveDir(RecoveryDir) then DeleteLater(RecoveryDir, 0, DeleteOnBoot);
  SetArrayLength(OldNames, 0);
  SetArrayLength(OldHashes, 0);
  SetArrayLength(SubDirs, 0);
  RecoveryDir := '';
end;

procedure UndoReplacement;
begin
  if RecoveryFailed then Exit;
  if RestorePrevious then DiscardRecovery
  else
  begin
    RecoveryFailed := True;
    Log('Recovery incomplete. Previous files retained in ' + RecoveryDir);
  end;
end;
