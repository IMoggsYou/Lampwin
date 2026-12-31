; MacWin installer texts (Russian). Loaded after Inno Setup's own messages for this
; language (see installer/MacWin.iss). Keep the [CustomMessages] keys the same in
; every file: tools/check_i18n.cmake checks them.

[Messages]
WelcomeLabel2=Будет установлен [name/ver] — анимация окон в стиле macOS: окна втягиваются в панель задач, как джинн, и вылетают обратно.%n%nLampwin работает в фоне, его значок находится в области уведомлений.

[CustomMessages]
AppComments=Анимация окон в стиле macOS для Windows 11
GroupStartup=Автозапуск:
TaskAutostart=Запускать Lampwin при входе в систему
RegisteringTask=Регистрация задачи запуска Lampwin…
LaunchMacWin=Запустить Lampwin
OpenSettings=Открыть параметры
ShortcutComment=Параметры анимации окон
DotNetDownloading=Скачивание .NET 10 Desktop Runtime с сайта Microsoft…
DotNetInstalling=Установка .NET 10 Desktop Runtime…
DotNetFailed=Не удалось установить .NET 10 Desktop Runtime (%1). Анимация работает и без него, но окну параметров он нужен. Его можно установить позже отсюда:%n%n%2
Arm64NotSupported=Для Lampwin нужен 64-разрядный процессор Intel или AMD (x64). Windows на ARM пока не поддерживается.
RemoveSettings=Удалить также текущие настройки и журналы Lampwin? Резервные копии и значки сохранятся.
CloseFailed=Не удалось безопасно закрыть Lampwin. Сохраните изменения, закройте Lampwin и повторите попытку.
BackupFailed=Не удалось сохранить прежние файлы Lampwin. Проверьте свободное место на диске и права доступа, затем повторите попытку.
CleanupFailed=Не удалось удалить некоторые файлы. Резервные копии и значки сохранены.
UpdatesTitle=Автоматические обновления
UpdatesSubtitle=Как Lampwin будет обновляться?
UpdatesText=Раз в день Lampwin спрашивает GitHub, не вышла ли новая версия. Он может сам скачать и установить её в фоне или сначала показать её в окне параметров.%n%nЭто можно изменить позже в параметрах, в разделе «Общие».
UpdatesAuto=Устанавливать обновления автоматически (рекомендуется)
RuntimeReady=.NET 10 Desktop Runtime готова.
RuntimeNeeded=Для настроек будет загружена среда .NET 10 Desktop Runtime с сайта Microsoft.
RetryRuntime=Повторить
EngineOnly=Продолжить без настроек
ManualUpdates=Проверять ежедневно, устанавливать вручную
NoUpdates=Не проверять автоматически
KeepSettings=Сохранить текущие настройки
VerifyFailed=Не удалось проверить некоторые файлы. Повторите установку перед запуском Lampwin.
StartupFailed=Не удалось настроить автозапуск. Повторите попытку в разделе «Общие».
ModeFailed=Не удалось сохранить режим обновлений. Повторите попытку в разделе «Общие».
SetupOptions=Параметры установки
TaskPrivileges=Запускать при входе с правами администратора
RuntimeRestart=Перезапустите Windows, чтобы завершить установку .NET, затем откройте настройки Lampwin.
SettingsUnavailable=Настройки станут доступны после установки .NET 10 Desktop Runtime.
