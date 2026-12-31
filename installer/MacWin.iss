; SPDX-License-Identifier: GPL-3.0-or-later
; MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

; MacWin installer (Inno Setup 6.5+). Build: cmake --build --preset x64 --target MacWinSetup
; Output: build\installer\MacWinSetup-<version>.exe
; Copyright (C) 2026 IMoggsYou - GPL-3.0-or-later - https://github.com/IMoggsYou/Lampwin

; The version comes from the repository's VERSION file (CMake also passes /DAppVersion).
#ifndef AppVersion
  #define VersionFile FileOpen(AddBackslash(SourcePath) + "..\VERSION")
  #define AppVersion Trim(FileRead(VersionFile))
  #expr FileClose(VersionFile)
#endif
#ifndef Bin
  #define Bin "..\build\x64\bin"
#endif
#define RepoUrl "https://github.com/IMoggsYou/Lampwin"

[Setup]
AppId={{6F0B3E9A-2C47-4E7B-9C1D-5A8E2B7F4D10}
AppName=Lampwin
AppVersion={#AppVersion}
AppVerName=Lampwin {#AppVersion}
AppPublisher=IMoggsYou
AppPublisherURL={#RepoUrl}
AppSupportURL={#RepoUrl}/issues
AppUpdatesURL={#RepoUrl}/releases
AppCopyright=Copyright (C) 2026 IMoggsYou
AppComments={cm:AppComments}
DefaultDirName={autopf}\MacWin
DisableProgramGroupPage=yes
DisableDirPage=auto
PrivilegesRequired=admin
; ARM64 PCs pass this check (x64 emulation) and are turned away in InitializeSetup with
; a clear message: the hooks cannot reach their native programs.
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.22000
OutputDir=..\build\installer
OutputBaseFilename=MacWinSetup-{#AppVersion}
SetupIconFile=..\assets\MacWin.ico
UninstallDisplayIcon={app}\MacWin.exe
UninstallDisplayName=Lampwin
Compression=lzma2/max
SolidCompression=yes
#if PREPROCVER >= 0x06060000
WizardStyle=modern dynamic
#else
WizardStyle=modern
#endif
WizardSizePercent=117,113
WizardResizable=yes
DisableReadyPage=no
; English unless Windows' display language is one of these.
ShowLanguageDialog=no
LanguageDetectionMethod=uilanguage
; MacWinHook64.dll is loaded into (nearly) every program: Restart Manager would offer to
; close them all. MacWin is stopped explicitly instead and an in-use DLL is set aside.
CloseApplications=no
RestartApplications=no
VersionInfoVersion={#AppVersion}
VersionInfoCompany=IMoggsYou
VersionInfoCopyright=Copyright (C) 2026 IMoggsYou. Licensed under GPL-3.0-or-later.
VersionInfoDescription=Lampwin Setup
VersionInfoProductName=Lampwin
VersionInfoProductVersion={#AppVersion}

[Languages]
; Inno Setup's own texts first, then MacWin's (installer/languages). English is the
; fallback for every other language.
Name: "english"; MessagesFile: "compiler:Default.isl,languages\English.isl"
Name: "polish"; MessagesFile: "compiler:Languages\Polish.isl,languages\Polish.isl"
Name: "chinesesimplified"; MessagesFile: "languages\base\ChineseSimplified.isl,languages\ChineseSimplified.isl"
Name: "hindi"; MessagesFile: "languages\base\Hindi.islu,languages\Hindi.isl"
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl,languages\Spanish.isl"
Name: "french"; MessagesFile: "compiler:Languages\French.isl,languages\French.isl"
Name: "arabic"; MessagesFile: "compiler:Languages\Arabic.isl,languages\Arabic.isl"
Name: "bengali"; MessagesFile: "languages\base\Bengali.islu,languages\Bengali.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl,languages\Russian.isl"
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl,languages\BrazilianPortuguese.isl"
Name: "japanese"; MessagesFile: "compiler:Languages\Japanese.isl,languages\Japanese.isl"

[Tasks]
Name: "autostart"; Description: "{cm:TaskAutostart}"; GroupDescription: "{cm:GroupStartup}"

#include "FileFlags.iss"
[Files]
Source: "{#Bin}\MacWin.exe"; DestDir: "{app}"; Flags: {#PayloadFlags}
Source: "{#Bin}\MacWinHook64.dll"; DestDir: "{app}"; Flags: {#PayloadFlags} uninsrestartdelete
; 32-bit programs: the helper puts MacWinHook32.dll into them (drawing stays in MacWin.exe).
Source: "{#Bin}\MacWinHook32.dll"; DestDir: "{app}"; Flags: {#PayloadFlags} uninsrestartdelete
Source: "{#Bin}\MacWinHelper32.exe"; DestDir: "{app}"; Flags: {#PayloadFlags}
Source: "{#Bin}\MacWin.Settings.exe"; DestDir: "{app}"; Flags: {#PayloadFlags}
Source: "{#Bin}\MacWin.Settings.dll"; DestDir: "{app}"; Flags: {#PayloadFlags}
Source: "{#Bin}\MacWin.Settings.runtimeconfig.json"; DestDir: "{app}"; Flags: {#PayloadFlags}
Source: "{#Bin}\MacWin.Settings.deps.json"; DestDir: "{app}"; Flags: {#PayloadFlags}
Source: "{#Bin}\MacWinTestWindow.exe"; DestDir: "{app}"; Flags: {#PayloadFlags}
; App icons that come with MacWin; the settings app imports them on its first start.
Source: "{#Bin}\app-icons\*"; DestDir: "{app}\app-icons"; Flags: {#PayloadFlags} recursesubdirs skipifsourcedoesntexist
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: {#PayloadFlags}
Source: "..\NOTICE"; DestDir: "{app}"; DestName: "NOTICE.txt"; Flags: {#PayloadFlags}
Source: "..\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: {#PayloadFlags}
Source: "..\third_party\minhook\LICENSE.txt"; DestDir: "{app}"; DestName: "MinHook-LICENSE.txt"; Flags: {#PayloadFlags}

[Icons]
Name: "{autoprograms}\Lampwin"; Filename: "{app}\MacWin.Settings.exe"; Comment: "{cm:ShortcutComment}"

[Run]
; File installation is complete and preferences have been checked before launch.
Filename: "{app}\MacWin.exe"; Description: "{cm:LaunchMacWin}"; Flags: postinstall nowait runasoriginaluser skipifsilent
Filename: "{app}\MacWin.Settings.exe"; Description: "{cm:OpenSettings}"; Flags: postinstall nowait runasoriginaluser unchecked skipifsilent; Check: CanOpenSettings

[UninstallRun]
Filename: "{app}\MacWin.exe"; Parameters: "--prepare-install ""{app}"""; Flags: runhidden waituntilterminated; RunOnceId: "QuitMacWin"
Filename: "{app}\MacWin.exe"; Parameters: "--remove-task"; Flags: runhidden waituntilterminated; RunOnceId: "RemoveTask"

[InstallDelete]
; MacWin became Lampwin in 1.5.0: the Start menu shortcut of an older version goes. The
; install folder, the settings and the scheduled task keep the name MacWin.
Type: files; Name: "{autoprograms}\MacWin.lnk"

[Code]
const
  // Microsoft.DotNet.DesktopRuntime.10, x64, 10.0.16. Verify both download paths.
  DesktopRuntimeUrl = 'https://download.microsoft.com/download/91e2a7be-db21-4df0-be3e-56aa8b96af02/5fe82fec-2fb4-4a85-871a-859550d33f4c/windowsdesktop-runtime-10.0.16-win-x64.exe';
  DesktopRuntimeSHA256 = 'cb64d47d25e65b95d9a33acacabc8742bf432db2cc687e0642765566fc3a3fd3';
  DesktopRuntimePage = 'https://dotnet.microsoft.com/download/dotnet/10.0';
  DesktopRuntimeFile = 'windowsdesktop-runtime-win-x64.exe';

var
  DownloadPage: TDownloadWizardPage;
  StartupBox: TNewCheckBox;
  UpdateMode: TNewComboBox;
  UpdateLabel: TNewStaticText;
  StartupKnown, EngineOnly, StartupFailed, ModeFailed: Boolean;
  StartupDir: String;
  UpdateBefore: Integer;
  RuntimeReady: Boolean;
  RuntimeDownloaded, RuntimeRestart: Boolean;
  ChoiceKnown: Boolean;
  SameAccount: Boolean;

#include "Maintenance.iss"

function SetRuntimeEnvironment(Name, Value: String): Boolean;
  external 'SetEnvironmentVariableW@kernel32.dll stdcall';
function ClearRuntimeEnvironment(Name: String; Value: Cardinal): Boolean;
  external 'SetEnvironmentVariableW@kernel32.dll stdcall';

// Exercise the exact program that needs .NET, before installation and after
// any attempted repair. Registry entries can survive a broken installation.
function HasDesktopRuntime10: Boolean;
var
  Status: Integer;
  OldValue, Variable: String;
begin
  Result := False;
  Variable := 'DOTNET_DISABLE_GUI_ERRORS';
  OldValue := GetEnv(Variable);
  if not SetRuntimeEnvironment(Variable, '1') then Exit;
  try
    Result := Exec(ExpandConstant('{tmp}\MacWin.Settings.exe'), '--check-runtime',
                   ExpandConstant('{tmp}'), SW_HIDE, ewWaitUntilTerminated, Status) and (Status = 0);
    if not Result then Log('Desktop runtime probe failed with ' + IntToStr(Status));
  finally
    if OldValue = '' then ClearRuntimeEnvironment(Variable, 0)
    else SetRuntimeEnvironment(Variable, OldValue);
  end;
end;

function InitializeSetup: Boolean;
begin
  Result := True;
  if IsArm64 then
  begin
    SuppressibleMsgBox(CustomMessage('Arm64NotSupported'), mbCriticalError, MB_OK, IDOK);
    Result := False;
    Exit;
  end;
end;

procedure InitializeWizard;
var
  Choice: Integer;
begin
  ExtractTemporaryFile('MacWin.exe');
  ExtractTemporaryFile('MacWin.Settings.exe');
  ExtractTemporaryFile('MacWin.Settings.dll');
  ExtractTemporaryFile('MacWin.Settings.runtimeconfig.json');
  ExtractTemporaryFile('MacWin.Settings.deps.json');
  RuntimeReady := HasDesktopRuntime10;
  DownloadPage := CreateDownloadPage(SetupMessage(msgWizardPreparing), CustomMessage('DotNetDownloading'), nil);
  // Exit codes are shared with SettingsStore::UpdateChoice. Never read or edit
  // the elevated account's profile when someone else started the installer.
  ChoiceKnown := False;
  if not WizardSilent then
    if ExecAsOriginalUser(ExpandConstant('{tmp}\MacWin.exe'), '--query-updates', '',
                          SW_HIDE, ewWaitUntilTerminated, Choice) then
    begin
      ChoiceKnown := (Choice >= 10) and (Choice <= 12);
      if ChoiceKnown then UpdateBefore := Choice - 10;
    end;

  // Keep the native directory chooser, keyboard order, DPI scaling and RTL mirroring.
  // The ready page owns both decisions. Silent runs never consult these controls.
  StartupBox := TNewCheckBox.Create(WizardForm);
  StartupBox.Parent := WizardForm.ReadyPage;
  StartupBox.Caption := CustomMessage('TaskPrivileges');
  StartupBox.Height := ScaleY(38);
  StartupBox.Anchors := [akLeft, akRight, akBottom];

  UpdateLabel := TNewStaticText.Create(WizardForm);
  UpdateLabel.Parent := WizardForm.ReadyPage;
  UpdateLabel.Caption := CustomMessage('UpdatesTitle');
  UpdateLabel.Anchors := [akLeft, akBottom];

  UpdateMode := TNewComboBox.Create(WizardForm);
  UpdateMode.Parent := WizardForm.ReadyPage;
  UpdateMode.Style := csDropDownList;
  UpdateMode.Anchors := [akLeft, akRight, akBottom];
  UpdateLabel.FocusControl := UpdateMode;
  if ChoiceKnown then
  begin
    UpdateMode.Items.Add(CustomMessage('UpdatesAuto'));
    UpdateMode.Items.Add(CustomMessage('ManualUpdates'));
    UpdateMode.Items.Add(CustomMessage('NoUpdates'));
    UpdateMode.ItemIndex := UpdateBefore;
  end else
  begin
    UpdateMode.Items.Add(CustomMessage('KeepSettings'));
    UpdateMode.ItemIndex := 0;
    UpdateMode.Enabled := False;
  end;

  UpdateMode.Left := WizardForm.ReadyMemo.Left;
  UpdateMode.Width := WizardForm.ReadyMemo.Width;
  UpdateMode.Top := WizardForm.ReadyMemo.Top + WizardForm.ReadyMemo.Height - UpdateMode.Height;
  UpdateLabel.Left := UpdateMode.Left;
  UpdateLabel.Top := UpdateMode.Top - UpdateLabel.Height - ScaleY(5);
  StartupBox.Left := UpdateMode.Left;
  StartupBox.Width := UpdateMode.Width;
  StartupBox.Top := UpdateLabel.Top - StartupBox.Height - ScaleY(8);
  WizardForm.ReadyMemo.Height := StartupBox.Top - WizardForm.ReadyMemo.Top - ScaleY(8);
end;

function CanOpenSettings: Boolean;
begin
  Result := RuntimeReady;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := PageID = wpSelectTasks;
end;

function UpdateReadyMemo(Space, NewLine, UserInfo, DirInfo, TypeInfo, ComponentsInfo,
                         GroupInfo, TasksInfo: String): String;
begin
  Result := DirInfo;
  if Result = '' then Result := ExpandConstant('{app}');
  Result := 'Lampwin {#AppVersion}' + NewLine + NewLine + Result;
  if RuntimeReady then Result := Result + NewLine + NewLine + CustomMessage('RuntimeReady')
  else Result := Result + NewLine + NewLine + CustomMessage('RuntimeNeeded');
end;

procedure CurPageChanged(CurPageID: Integer);
var
  Choice, PreviousHeight, Extra: Integer;
begin
  if (CurPageID = wpReady) and not WizardSilent then
  begin
    WizardForm.PageNameLabel.Caption := CustomMessage('SetupOptions');
    if StartupDir <> ExpandConstant('{app}') then
    begin
      StartupDir := ExpandConstant('{app}');
      StartupBox.Caption := CustomMessage('TaskPrivileges');
      StartupKnown := not FileExists(ExpandConstant('{app}\MacWin.exe'));
      StartupBox.Checked := WizardIsTaskSelected('autostart');
      if not StartupKnown and RuntimeReady then
        if ExecAsOriginalUser(ExpandConstant('{tmp}\MacWin.Settings.exe'),
             '--query-startup "' + ExpandConstant('{app}\MacWin.exe') + '"', '',
             SW_HIDE, ewWaitUntilTerminated, Choice) then
        begin
          StartupKnown := (Choice = 20) or (Choice = 21);
          if StartupKnown then StartupBox.Checked := Choice = 21;
        end;
      StartupBox.Enabled := StartupKnown;
      if not StartupKnown then
      begin
        StartupBox.Checked := False;
        StartupBox.Caption := CustomMessage('GroupStartup') + ' ' + CustomMessage('KeepSettings');
      end;
    end;
  end;
  if CurPageID = wpFinished then
  begin
    if StartupFailed or ModeFailed or EngineOnly or RuntimeRestart then
    begin
      PreviousHeight := WizardForm.FinishedLabel.Height;
      WizardForm.FinishedLabel.Caption := '';
      if StartupFailed then WizardForm.FinishedLabel.Caption := CustomMessage('StartupFailed') + #13#10;
      if ModeFailed then WizardForm.FinishedLabel.Caption := WizardForm.FinishedLabel.Caption + CustomMessage('ModeFailed') + #13#10;
      if RuntimeRestart then
        WizardForm.FinishedLabel.Caption := WizardForm.FinishedLabel.Caption + CustomMessage('RuntimeRestart')
      else if EngineOnly then
        WizardForm.FinishedLabel.Caption := WizardForm.FinishedLabel.Caption + CustomMessage('SettingsUnavailable') + #13#10 + DesktopRuntimePage;
      // Longer translated recovery instructions must not overlap the launch choices.
      WizardForm.AdjustLabelHeight(WizardForm.FinishedLabel);
      Extra := WizardForm.FinishedLabel.Height - PreviousHeight;
      if (Extra > 0) and WizardForm.RunList.Visible then
      begin
        WizardForm.RunList.Top := WizardForm.RunList.Top + Extra;
        if WizardForm.RunList.Height > Extra + ScaleY(52) then
          WizardForm.RunList.Height := WizardForm.RunList.Height - Extra;
      end;
    end;
  end;
end;

function UpdateSettings: String;
begin
  case UpdateMode.ItemIndex of
    0: Result := 'updateCheck=1 updateAutoInstall=1';
    1: Result := 'updateCheck=1 updateAutoInstall=0';
    2: Result := 'updateCheck=0';
  end;
end;

// Runs the Microsoft runtime installer quietly. 3010 = done, restart pending; 1638 =
// a newer one is already there.
procedure InstallDesktopRuntime(const Installer: String);
var
  ResultCode: Integer;
begin
  if not RuntimeDownloaded or not PlainFile(Installer) or
     (CompareText(GetSHA256OfFile(Installer), DesktopRuntimeSHA256) <> 0) then
  begin
    Log('Runtime package unavailable or invalid');
    RuntimeReady := False;
    Exit;
  end;
  WizardForm.StatusLabel.Caption := CustomMessage('DotNetInstalling');
  if Exec(Installer, '/install /quiet /norestart', '', SW_HIDE, ewWaitUntilTerminated, ResultCode) and
     ((ResultCode = 0) or (ResultCode = 3010) or (ResultCode = 1638)) then
  begin
    // A successful probe and a pending Windows restart are independent.
    // Never force a restart, especially during an unattended update.
    if ResultCode = 3010 then RuntimeRestart := True;
    RuntimeReady := HasDesktopRuntime10;
  end;
  if not RuntimeReady then Log('Runtime setup returned ' + IntToStr(ResultCode));
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Answer: Integer;
  Detail: String;
begin
  Result := True;
  if WizardSilent or (CurPageID <> wpReady) then Exit;
  if StartupKnown then
  begin
    if StartupBox.Checked then WizardSelectTasks('autostart')
    else WizardSelectTasks('!autostart');
  end;
  EngineOnly := False;
  while not RuntimeReady do
  begin
    Result := False;
    RuntimeDownloaded := False;
    Detail := '.NET 10';
    DownloadPage.Clear;
    DownloadPage.Add(DesktopRuntimeUrl, DesktopRuntimeFile, DesktopRuntimeSHA256);
    DownloadPage.Show;
    try
      try
        DownloadPage.Download;
        RuntimeDownloaded := True;
      except
        if DownloadPage.AbortedByUser then Exit;
        Detail := GetExceptionMessage;
      end;
    finally
      DownloadPage.Hide;
    end;
    if RuntimeDownloaded then InstallDesktopRuntime(ExpandConstant('{tmp}\'+ DesktopRuntimeFile));
    if not RuntimeReady then
    begin
      if RuntimeRestart then
        Answer := TaskDialogMsgBox(CustomMessage('SettingsUnavailable'), CustomMessage('RuntimeRestart'),
          mbInformation, MB_OKCANCEL, [CustomMessage('EngineOnly')], 0)
      else
        Answer := TaskDialogMsgBox(CustomMessage('SettingsUnavailable'),
          FmtMessage(CustomMessage('DotNetFailed'), [Detail, DesktopRuntimePage]), mbError,
          MB_YESNOCANCEL, [CustomMessage('RetryRuntime'), CustomMessage('EngineOnly')], 0);
      if (Answer = IDNO) or (Answer = IDOK) then
      begin
        EngineOnly := True;
        Break;
      end;
      if Answer <> IDYES then Exit;
    end;
  end;
  Result := True;
end;

// An installer must wait for a clean shutdown of the specific installation.
// A timeout, a refused save or a different running copy stops the update.
function PrepareHost(const Exe: String): Boolean;
var
  ResultCode: Integer;
begin
  Result := Exec(Exe, '--prepare-install "' + ExpandConstant('{app}') + '"', '',
                 SW_HIDE, ewWaitUntilTerminated, ResultCode) and (ResultCode = 0);
  if not Result then Log('Host preflight failed, status ' + IntToStr(ResultCode));
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  if WizardSilent then StartupKnown := not FileExists(ExpandConstant('{app}\MacWin.exe'));
  if WizardSilent and not RuntimeReady then
  try
    RuntimeDownloaded := False;
    DownloadTemporaryFile(DesktopRuntimeUrl, DesktopRuntimeFile, DesktopRuntimeSHA256, nil);
    RuntimeDownloaded := True;
  except
    Log('.NET runtime download failed: ' + GetExceptionMessage);
  end;
  if WizardSilent and not RuntimeReady and RuntimeDownloaded then
    InstallDesktopRuntime(ExpandConstant('{tmp}\' + DesktopRuntimeFile));
  // Never trade a working installation for an inaccessible panel during an update.
  if not RuntimeReady and not EngineOnly and FileExists(ExpandConstant('{app}\MacWin.exe')) then
  begin
    if RuntimeRestart then Result := CustomMessage('RuntimeRestart')
    else Result := FmtMessage(CustomMessage('DotNetFailed'), ['.NET 10', DesktopRuntimePage]);
    Exit;
  end;
  Result := CustomMessage('CloseFailed');
  if not PrepareHost(ExpandConstant('{tmp}\MacWin.exe')) then Exit;
  Result := CustomMessage('BackupFailed');
  try
    if StagePrevious(ExpandConstant('{app}')) then Result := '';
  except
    Log('Could not stage installed files - ' + GetExceptionMessage);
  end;
  if Result <> '' then UndoReplacement;
end;

// Check all executable payloads before dropping the previous installation.
// The digests are computed by ISPP from the build that is actually packaged.
function VerifiedPayload: Boolean;
begin
  Result := False;
  if not SameDigest(ExpandConstant('{app}\MacWin.exe'), '{#LowerCase(GetSHA256OfFile(AddBackslash(Bin) + "MacWin.exe"))}') then Exit;
  if not SameDigest(ExpandConstant('{app}\MacWinHook64.dll'), '{#LowerCase(GetSHA256OfFile(AddBackslash(Bin) + "MacWinHook64.dll"))}') then Exit;
  if not SameDigest(ExpandConstant('{app}\MacWinHook32.dll'), '{#LowerCase(GetSHA256OfFile(AddBackslash(Bin) + "MacWinHook32.dll"))}') then Exit;
  if not SameDigest(ExpandConstant('{app}\MacWinHelper32.exe'), '{#LowerCase(GetSHA256OfFile(AddBackslash(Bin) + "MacWinHelper32.exe"))}') then Exit;
  if not SameDigest(ExpandConstant('{app}\MacWin.Settings.exe'), '{#LowerCase(GetSHA256OfFile(AddBackslash(Bin) + "MacWin.Settings.exe"))}') then Exit;
  if not SameDigest(ExpandConstant('{app}\MacWin.Settings.dll'), '{#LowerCase(GetSHA256OfFile(AddBackslash(Bin) + "MacWin.Settings.dll"))}') then Exit;
  if not SameDigest(ExpandConstant('{app}\MacWin.Settings.runtimeconfig.json'), '{#LowerCase(GetSHA256OfFile(AddBackslash(Bin) + "MacWin.Settings.runtimeconfig.json"))}') then Exit;
  if not SameDigest(ExpandConstant('{app}\MacWin.Settings.deps.json'), '{#LowerCase(GetSHA256OfFile(AddBackslash(Bin) + "MacWin.Settings.deps.json"))}') then Exit;
  if not SameDigest(ExpandConstant('{app}\MacWinTestWindow.exe'), '{#LowerCase(GetSHA256OfFile(AddBackslash(Bin) + "MacWinTestWindow.exe"))}') then Exit;
  Result := True;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Exe, Args: String;
  Status: Integer;
begin
  if CurStep <> ssPostInstall then Exit;
  if not VerifiedPayload then
  begin
    Log('Payload verification failed before startup registration');
    UndoReplacement;
    RaiseException(CustomMessage('VerifyFailed'));
  end;
  DiscardRecovery;
  Exe := ExpandConstant('{app}\MacWin.exe');
  // Existing silent updates keep the actual scheduled task, including its owner
  // and logon trigger. Setup's saved task choice may predate a Settings edit.
  if StartupKnown then
  begin
    WizardForm.StatusLabel.Caption := CustomMessage('RegisteringTask');
    Args := '--install-task';
    if (WizardSilent and not WizardIsTaskSelected('autostart')) or
       (not WizardSilent and not StartupBox.Checked) then Args := Args + ' --no-logon';
    if not Exec(Exe, Args, '', SW_HIDE, ewWaitUntilTerminated, Status) or (Status <> 0) then
    begin
      StartupFailed := True;
      Log('Startup task failed: ' + IntToStr(Status));
    end;
  end;
  if not WizardSilent and ChoiceKnown and (UpdateMode.ItemIndex <> UpdateBefore) then
    if not ExecAsOriginalUser(Exe, '--configure ' + UpdateSettings, '', SW_HIDE, ewWaitUntilTerminated, Status)
       or (Status <> 0) then
    begin
      ModeFailed := True;
      Log('Preferences failed: ' + IntToStr(Status));
    end;
  if WizardSilent then
    if not ExecAsOriginalUser(Exe, '--background', '', SW_SHOWNORMAL, ewNoWait, Status) then
      Log('Background launch failed: ' + IntToStr(Status));
end;

procedure DeinitializeSetup;
begin
  if RecoveryArmed then UndoReplacement;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Exe, Command, Key: String;
  ResultCode: Integer;
begin
  if CurUninstallStep = usUninstall then
  begin
    Exe := ExpandConstant('{app}\MacWin.exe');
    if not FileExists(Exe) then Exit;
    if not PrepareHost(Exe) then
    begin
      SuppressibleMsgBox(CustomMessage('CloseFailed'), mbError, MB_OK, IDOK);
      Abort;
    end;
    SameAccount := Exec(Exe, '--same-profile', '', SW_HIDE, ewWaitUntilTerminated, ResultCode)
                   and (ResultCode = 0);
    if not SameAccount then Exit;
    Key := 'Software\Microsoft\Windows\CurrentVersion\Run';
    if RegQueryStringValue(HKCU, Key, 'MacWin', Command) then
      if (CompareText(Trim(Command), Exe) = 0) or (CompareText(Trim(Command), '"' + Exe + '"') = 0) or
         (CompareText(Trim(Command), '"' + Exe + '" --background') = 0) then
        RegDeleteValue(HKCU, Key, 'MacWin');
  end;
  if (CurUninstallStep = usPostUninstall) and SameAccount and not UninstallSilent then
    if MsgBox(CustomMessage('RemoveSettings'), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      if not RemovePreferences(ExpandConstant('{userappdata}\MacWin'), ExpandConstant('{localappdata}\MacWin')) then
        MsgBox(CustomMessage('CleanupFailed'), mbInformation, MB_OK);
end;
