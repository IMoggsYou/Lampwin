; MacWin installer texts (Spanish). Loaded after Inno Setup's own messages for this
; language (see installer/MacWin.iss). Keep the [CustomMessages] keys the same in
; every file: tools/check_i18n.cmake checks them.

[Messages]
WelcomeLabel2=Se instalará [name/ver]: animaciones de ventanas al estilo de macOS. Las ventanas caen en la barra de tareas como un genio y vuelven a salir volando.%n%nLampwin se ejecuta en segundo plano, con un icono en el área de notificación.

[CustomMessages]
AppComments=Animaciones de ventanas al estilo de macOS para Windows 11
GroupStartup=Inicio:
TaskAutostart=Iniciar Lampwin al iniciar sesión
RegisteringTask=Registrando la tarea de inicio de Lampwin…
LaunchMacWin=Iniciar Lampwin
OpenSettings=Abrir la configuración
ShortcutComment=Configuración de las animaciones de ventanas
DotNetDownloading=Descargando .NET 10 Desktop Runtime de Microsoft…
DotNetInstalling=Instalando .NET 10 Desktop Runtime…
DotNetFailed=No se pudo instalar .NET 10 Desktop Runtime (%1). Las animaciones funcionan sin él, pero la ventana de configuración lo necesita. Puedes descargarlo más tarde desde:%n%n%2
Arm64NotSupported=Lampwin necesita un procesador Intel o AMD de 64 bits (x64). Windows en ARM todavía no es compatible.
RemoveSettings=¿Quieres eliminar también los ajustes actuales y los registros de Lampwin? Se conservarán las copias de seguridad y los iconos.
CloseFailed=No se pudo cerrar Lampwin de forma segura. Guarda los cambios, cierra Lampwin y vuelve a intentarlo.
BackupFailed=No se pudieron conservar los archivos anteriores de Lampwin. Comprueba el espacio en disco y los permisos antes de volver a intentarlo.
CleanupFailed=No se pudieron eliminar algunos archivos. Se conservaron las copias de seguridad y los iconos.
UpdatesTitle=Actualizaciones automáticas
UpdatesSubtitle=¿Cómo debe mantenerse al día Lampwin?
UpdatesText=Una vez al día Lampwin pregunta a GitHub si hay una versión nueva. Puede descargarla e instalarla solo en segundo plano, o mostrártela primero en la ventana de configuración.%n%nPuedes cambiarlo más tarde en la configuración, en General.
UpdatesAuto=Instalar actualizaciones automáticamente (recomendado)
RuntimeReady=.NET 10 Desktop Runtime está listo.
RuntimeNeeded=Se descargará .NET 10 Desktop Runtime de Microsoft para los ajustes.
RetryRuntime=Reintentar
EngineOnly=Continuar sin los ajustes
ManualUpdates=Buscar a diario e instalar manualmente
NoUpdates=No buscar automáticamente
KeepSettings=Mantener los ajustes actuales
VerifyFailed=No se verificaron algunos archivos. Repite la instalación antes de abrir Lampwin.
StartupFailed=No se pudo configurar el inicio automático. Vuelve a intentarlo en General.
ModeFailed=No se guardó el modo de actualización. Vuelve a intentarlo en General.
SetupOptions=Opciones de instalación
TaskPrivileges=Ejecutar como administrador al iniciar sesión
RuntimeRestart=Reinicia Windows para completar la instalación de .NET y abre los ajustes de Lampwin.
SettingsUnavailable=Los ajustes estarán disponibles tras instalar .NET 10 Desktop Runtime.
