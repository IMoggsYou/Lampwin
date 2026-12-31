; MacWin installer texts (Polish). Loaded after Inno Setup's own messages for this
; language (see installer/MacWin.iss). Keep the [CustomMessages] keys the same in
; every file: tools/check_i18n.cmake checks them.

[Messages]
WelcomeLabel2=Zostanie zainstalowany [name/ver] – animacje okien w stylu macOS: okna wpadają do paska zadań jak dżin i wylatują z niego z powrotem.%n%nLampwin działa w tle, z ikoną w obszarze powiadomień.

[CustomMessages]
AppComments=Animacje okien w stylu macOS dla Windows 11
GroupStartup=Uruchamianie:
TaskAutostart=Uruchamiaj Lampwin po zalogowaniu
RegisteringTask=Rejestrowanie zadania uruchamiania Lampwin…
LaunchMacWin=Uruchom Lampwin
OpenSettings=Otwórz ustawienia
ShortcutComment=Ustawienia animacji okien
DotNetDownloading=Pobieranie .NET 10 Desktop Runtime od Microsoftu…
DotNetInstalling=Instalowanie .NET 10 Desktop Runtime…
DotNetFailed=Nie udało się zainstalować .NET 10 Desktop Runtime (%1). Animacje działają i bez niego, ale okno ustawień go potrzebuje. Możesz go pobrać później ze strony:%n%n%2
Arm64NotSupported=Lampwin wymaga 64-bitowego procesora Intel lub AMD (x64). Windows na ARM nie jest jeszcze obsługiwany.
RemoveSettings=Usunąć też bieżące ustawienia i dzienniki Lampwin? Kopie zapasowe i ikony zostaną zachowane.
CloseFailed=Nie udało się bezpiecznie zamknąć Lampwin. Zapisz zmiany, zamknij Lampwin i spróbuj ponownie.
BackupFailed=Nie udało się zabezpieczyć poprzednich plików Lampwin. Sprawdź wolne miejsce na dysku i uprawnienia, a potem spróbuj ponownie.
CleanupFailed=Nie udało się usunąć części plików. Zachowano kopie zapasowe i ikony.
UpdatesTitle=Automatyczne aktualizacje
UpdatesSubtitle=Jak Lampwin ma być aktualizowany?
UpdatesText=Raz dziennie Lampwin pyta GitHub, czy jest nowa wersja. Może ją sam pobrać i zainstalować w tle albo najpierw pokazać ją w oknie ustawień.%n%nMożesz to później zmienić w ustawieniach, w sekcji Ogólne.
UpdatesAuto=Instaluj aktualizacje automatycznie (zalecane)
RuntimeReady=Środowisko .NET 10 Desktop Runtime jest gotowe.
RuntimeNeeded=Instalator pobierze od Microsoftu .NET 10 Desktop Runtime dla panelu ustawień.
RetryRuntime=Spróbuj ponownie
EngineOnly=Kontynuuj bez panelu ustawień
ManualUpdates=Sprawdzaj codziennie, instaluj ręcznie
NoUpdates=Nie sprawdzaj automatycznie
KeepSettings=Zachowaj dotychczasowe ustawienia
VerifyFailed=Nie udało się potwierdzić poprawności plików. Powtórz instalację przed uruchomieniem Lampwin.
StartupFailed=Nie udało się ustawić autostartu. Ponów zmianę w sekcji Ogólne.
ModeFailed=Nie udało się zapisać trybu aktualizacji. Ponów zmianę w sekcji Ogólne.
SetupOptions=Opcje instalacji
TaskPrivileges=Uruchamiaj po zalogowaniu z uprawnieniami administratora
RuntimeRestart=Uruchom ponownie Windows, aby dokończyć instalację .NET. Następnie otwórz ustawienia Lampwin.
SettingsUnavailable=Panel ustawień będzie dostępny po zainstalowaniu .NET 10 Desktop Runtime.
