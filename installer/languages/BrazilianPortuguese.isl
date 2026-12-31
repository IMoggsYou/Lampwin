; MacWin installer texts (BrazilianPortuguese). Loaded after Inno Setup's own messages for this
; language (see installer/MacWin.iss). Keep the [CustomMessages] keys the same in
; every file: tools/check_i18n.cmake checks them.

[Messages]
WelcomeLabel2=Será instalado o [name/ver]: animações de janelas no estilo do macOS. As janelas caem na barra de tarefas como um gênio e saem voando de volta.%n%nO Lampwin é executado em segundo plano, com um ícone na área de notificação.

[CustomMessages]
AppComments=Animações de janelas no estilo do macOS para o Windows 11
GroupStartup=Inicialização:
TaskAutostart=Iniciar o Lampwin ao entrar
RegisteringTask=Registrando a tarefa de inicialização do Lampwin…
LaunchMacWin=Iniciar o Lampwin
OpenSettings=Abrir as configurações
ShortcutComment=Configurações das animações de janelas
DotNetDownloading=Baixando o .NET 10 Desktop Runtime da Microsoft…
DotNetInstalling=Instalando o .NET 10 Desktop Runtime…
DotNetFailed=Não foi possível instalar o .NET 10 Desktop Runtime (%1). As animações funcionam sem ele, mas a janela de configurações precisa dele. Você pode baixá-lo depois em:%n%n%2
Arm64NotSupported=O Lampwin precisa de um processador Intel ou AMD de 64 bits (x64). O Windows em ARM ainda não é compatível.
RemoveSettings=Remover também as configurações atuais e os logs do Lampwin? Os backups e ícones serão mantidos.
CloseFailed=Não foi possível fechar o Lampwin com segurança. Salve as alterações, feche o Lampwin e tente novamente.
BackupFailed=Não foi possível preservar os arquivos anteriores do Lampwin. Verifique o espaço em disco e as permissões e tente novamente.
CleanupFailed=Não foi possível remover alguns arquivos. Os backups e ícones foram mantidos.
UpdatesTitle=Atualizações automáticas
UpdatesSubtitle=Como o Lampwin deve se manter atualizado?
UpdatesText=Uma vez por dia o Lampwin pergunta ao GitHub se há uma nova versão. Ele pode baixá-la e instalá-la sozinho em segundo plano, ou mostrá-la primeiro na janela de configurações.%n%nVocê pode mudar isso depois nas configurações, em Geral.
UpdatesAuto=Instalar atualizações automaticamente (recomendado)
RuntimeReady=O .NET 10 Desktop Runtime está pronto.
RuntimeNeeded=O instalador baixará o .NET 10 Desktop Runtime da Microsoft para as configurações.
RetryRuntime=Tentar novamente
EngineOnly=Continuar sem as configurações
ManualUpdates=Verificar diariamente e instalar manualmente
NoUpdates=Não verificar automaticamente
KeepSettings=Manter configurações atuais
VerifyFailed=Não foi possível verificar alguns arquivos. Repita a instalação antes de abrir o Lampwin.
StartupFailed=Não foi possível definir a inicialização. Tente novamente em Geral.
ModeFailed=O modo de atualização não foi salvo. Tente novamente em Geral.
SetupOptions=Opções de instalação
TaskPrivileges=Executar como administrador ao entrar
RuntimeRestart=Reinicie o Windows para concluir a instalação do .NET e abra as configurações do Lampwin.
SettingsUnavailable=As configurações ficarão disponíveis após instalar o .NET 10 Desktop Runtime.
