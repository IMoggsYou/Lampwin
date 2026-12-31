; MacWin installer texts (English). Loaded after Inno Setup's own messages for this
; language (see installer/MacWin.iss). Keep the [CustomMessages] keys the same in
; every file: tools/check_i18n.cmake checks them.

[Messages]
WelcomeLabel2=This will install [name/ver] – macOS-style window animations: windows fall into the taskbar like a genie and fly back out.%n%nLampwin runs in the background with an icon in the notification area.

[CustomMessages]
AppComments=macOS-style window animations for Windows 11
GroupStartup=Startup:
TaskAutostart=Start Lampwin when I sign in
RegisteringTask=Registering Lampwin's startup task…
LaunchMacWin=Start Lampwin
OpenSettings=Open the settings
ShortcutComment=Window animation settings
DotNetDownloading=Downloading the .NET 10 Desktop Runtime from Microsoft…
DotNetInstalling=Installing the .NET 10 Desktop Runtime…
DotNetFailed=The .NET 10 Desktop Runtime could not be installed (%1). The animations work without it, but the settings window needs it. You can get it later from:%n%n%2
Arm64NotSupported=Lampwin needs a 64-bit Intel or AMD (x64) processor. Windows on ARM is not supported yet.
RemoveSettings=Also remove your current Lampwin settings and logs? Backups and icons will be kept.
CloseFailed=Lampwin could not close safely. Save your changes, close Lampwin and try again.
BackupFailed=The previous Lampwin files could not be secured. Check disk space and permissions before retrying.
CleanupFailed=Some files could not be removed. Backups and icons were kept.
UpdatesTitle=Automatic updates
UpdatesSubtitle=How should Lampwin stay up to date?
UpdatesText=Once a day Lampwin asks GitHub whether a new version is out. It can download and install it by itself in the background, or show it to you in the settings window first.%n%nYou can change this later in the settings, under General.
UpdatesAuto=Install updates automatically (recommended)
RuntimeReady=.NET 10 Desktop Runtime is ready.
RuntimeNeeded=Setup will download .NET 10 Desktop Runtime from Microsoft for Settings.
RetryRuntime=Try again
EngineOnly=Continue without Settings
ManualUpdates=Check daily and install manually
NoUpdates=Do not check automatically
KeepSettings=Keep existing preferences
VerifyFailed=Some Lampwin files could not be verified. Run Setup again before starting Lampwin.
StartupFailed=Reopen General in Settings to retry the sign-in option.
ModeFailed=Settings could not save the update mode. Try again under General.
SetupOptions=Installation options
TaskPrivileges=Run with administrator privileges at sign-in
RuntimeRestart=Restart Windows to finish setting up .NET, then open Lampwin Settings.
SettingsUnavailable=Settings will be available after you install .NET 10 Desktop Runtime.
