; MacWin installer texts (ChineseSimplified). Loaded after Inno Setup's own messages for this
; language (see installer/MacWin.iss). Keep the [CustomMessages] keys the same in
; every file: tools/check_i18n.cmake checks them.

[Messages]
WelcomeLabel2=即将安装 [name/ver]——macOS 风格的窗口动画：窗口会像神灯一样落入任务栏，再从中飞出。%n%nLampwin 在后台运行，图标位于通知区域。

[CustomMessages]
AppComments=为 Windows 11 带来 macOS 风格的窗口动画
GroupStartup=启动：
TaskAutostart=登录时启动 Lampwin
RegisteringTask=正在注册 Lampwin 启动任务…
LaunchMacWin=启动 Lampwin
OpenSettings=打开设置
ShortcutComment=窗口动画设置
DotNetDownloading=正在从 Microsoft 下载 .NET 10 桌面运行时…
DotNetInstalling=正在安装 .NET 10 桌面运行时…
DotNetFailed=无法安装 .NET 10 桌面运行时（%1）。动画无需它也能正常工作，但设置窗口需要它。你可以稍后从以下网址获取：%n%n%2
Arm64NotSupported=Lampwin 需要 64 位 Intel 或 AMD (x64) 处理器。暂不支持 ARM 版 Windows。
RemoveSettings=是否同时删除 Lampwin 的当前设置和日志？备份和图标会保留。
CloseFailed=无法安全关闭 Lampwin。请保存更改，关闭 Lampwin 后重试。
BackupFailed=无法保留原有的 Lampwin 文件。请检查磁盘空间和权限后重试。
CleanupFailed=无法删除部分文件。备份和图标已保留。
UpdatesTitle=自动更新
UpdatesSubtitle=Lampwin 应如何保持最新？
UpdatesText=Lampwin 每天会询问一次 GitHub 是否有新版本。它可以在后台自动下载并安装新版本，也可以先在设置窗口中向你显示。%n%n你之后可以在设置的“通用”中更改此项。
UpdatesAuto=自动安装更新（推荐）
RuntimeReady=.NET 10 Desktop Runtime 已就绪。
RuntimeNeeded=安装程序将从 Microsoft 下载设置所需的 .NET 10 Desktop Runtime。
RetryRuntime=重试
EngineOnly=不启用设置并继续
ManualUpdates=每天检查，手动安装
NoUpdates=不自动检查
KeepSettings=保留现有设置
VerifyFailed=部分文件无法验证。请在启动 Lampwin 前重新安装。
StartupFailed=无法设置登录时启动。请在“常规”中重试。
ModeFailed=无法保存更新模式。请在“常规”中重试。
SetupOptions=安装选项
TaskPrivileges=登录时以管理员权限运行
RuntimeRestart=请重启 Windows 完成 .NET 安装，然后打开 Lampwin 设置。
SettingsUnavailable=安装 .NET 10 Desktop Runtime 后即可使用设置。
