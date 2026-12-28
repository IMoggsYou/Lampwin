// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

// MacWin host: tray icon, settings, hook installation, IPC and the GPU renderer.

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <memory>
#include <string>
#include <vector>
#include "common/names.h"
#include "common/ipc.h"
#include "common/strutil.h"
#include "host/app_icon.h"
#include "host/crash.h"
#include "host/desktop/appearance.h"
#include "host/desktop/hot_corners.h"
#include "host/desktop/overview.h"
#include "host/elevation.h"
#include "host/helper32.h"
#include "host/i18n.h"
#include "host/injector.h"
#include "host/ipc_server.h"
#include "host/island/island_host.h"
#include "host/log.h"
#include "host/maintenance.h"
#include "host/render/device.h"
#include "host/settings_store.h"
#include "host/taskbar_locator.h"
#include "host/updater.h"
#include "host/widgets/widget_host.h"
#include "host/widgets/widget_snapshot.h"
#include "host/win_events.h"
#include "host/window_frame.h"
#include "version.h"

namespace {

const UINT WM_APP_TRAY = WM_APP + 1;
const UINT WM_APP_HELPER_EXITED = WM_APP + 3;
const UINT WM_APP_UPDATE = WM_APP + 4;
const UINT WM_APP_WIDGETS = WM_APP + 5;
const UINT WM_APP_HOT_CORNER = WM_APP + 6;
const UINT WM_APP_LOCATED = WM_APP + 7;
const UINT WM_APP_ISLAND = WM_APP + 8;
const UINT WM_APP_FOREGROUND = WM_APP + 9;
const UINT_PTR kPreloadTimer = 1;
const UINT_PTR kUpdateTimer = 2;
const UINT_PTR kAppearanceTimer = 3;
const UINT_PTR kGameTimer = 4;
const UINT kFirstUpdateCheckMs = 60 * 1000;           // after start: let the session settle
const UINT kUpdateCheckEveryMs = 3 * 60 * 60 * 1000;  // the updater checks at most once a day
const int kHotkeyQuit = 1;
const int kHotkeyOverview = 2;
// Settings app -> host (src/common/names.h has the rest): wParam 1 = check now, 2 = install.
const wchar_t kUpdateMessage[] = L"MacWin_" MACWIN_NS L"Update_v1";
const wchar_t kReleasesUrl[] = L"https://github.com/IMoggsYou/Lampwin/releases";

// Windows 11's energy saver (its status: 0 off, 1 on, 2 on with more savings) and the
// battery saver of older versions (1 on). Windows sends the current value when we register.
const GUID kEnergySaverStatus = {0x550e8400, 0xe29b, 0x41d4, {0xa7, 0x16, 0x44, 0x66, 0x55, 0x44, 0x00, 0x00}};
const GUID kPowerSavingStatus = {0xe00958c0, 0xc213, 0x4ace, {0xac, 0x77, 0xfe, 0xcc, 0xed, 0x2e, 0xee, 0xa5}};

// Games from Riot, Steam and Epic. Their anti-cheat (Riot Vanguard above all) reports
// each attempt to load the DLL into them, and Windows makes one at every window event of
// theirs while WH_CBT is installed, so the hook comes off while one of them runs.
bool IsLauncherGame(const mw::ImageNames& n) {
    return wcscmp(n.baseNoExt, L"league of legends") == 0 || wcscmp(n.baseNoExt, L"valorant-win64-shipping") == 0 ||
           wcsstr(n.full, L"\\steamapps\\common\\") ||
           (wcsstr(n.full, L"\\epic games\\") && !wcsstr(n.full, L"\\epic games\\launcher\\"));
}

// Windows' "Animation effects" (Settings > Accessibility > Visual effects).
bool SystemAnimationsOn() {
    BOOL on = TRUE;
    return !SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0) || on;
}

enum MenuId : UINT {
    ID_SETTINGS = 100,
    ID_ENABLED,
    ID_WIDGETS,
    ID_OVERVIEW,
    ID_DEVMODE,
    ID_OPEN_LOG,
    ID_UPDATE,
    ID_QUIT,
};

// What a click on the current notification balloon does.
enum class BalloonAction { None, UpdateDialog, ReleaseNotes };

class App {
public:
    bool Init(HINSTANCE hInst);
    void Shutdown();

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    void BeginShutdown();
    bool closing_ = false;
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    void AddTrayIcon();
    void UpdateTrayIcon();
    void ShowMenu();
    void ShowBalloon(const std::wstring& title, const std::wstring& text, BalloonAction action);
    void OnUpdateEvent(WPARAM event);
    void ShowUpdateDialog();
    void StartUpdate();
    void RunInstaller();
    bool SaveSettings(bool fromWidget = false);
    void ApplyChanges(const HostSettings& before, bool fromWidget = false);
    void OnForeground();
    void ApplyWidgets();
    void ApplyIsland();
    void OnIslandRequest(WPARAM request, LPARAM lp);
    void ApplyDesktop();
    void ToggleOverview();
    void CheckGame();
    void OnHotCorner(CornerAction action, POINT pt);
    void OnPowerSetting(const POWERBROADCAST_SETTING* setting);
    void OnWidgetRequest(WPARAM request, LPARAM lp);
    void RefreshWindowCorners();
    void ReloadSettings();
    void OpenSettingsApp(const wchar_t* page = nullptr);
    void OpenAsUser(const std::wstring& path);
    std::wstring ExeDir() const;

    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT taskbarCreatedMsg_ = 0;
    UINT reloadMsg_ = 0;
    UINT quitMsg_ = 0;
    UINT cornersMsg_ = 0;
    UINT updateMsg_ = 0;
    UINT overviewMsg_ = 0;
    bool overviewRegistered_ = false;
    HPOWERNOTIFY powerNotify_[2] = {};
    bool energySaver_ = false, batterySaver_ = false;
    bool elevated_ = false;
    BalloonAction balloon_ = BalloonAction::None;
    std::wstring manualInstall_;
    HICON iconOn_ = nullptr, iconOff_ = nullptr;
    bool trayAdded_ = false;
    HANDLE game_ = nullptr;   // the running game WH_CBT is off for

    HANDLE shutdownEvent_ = nullptr;
    HANDLE aliveMutex_ = nullptr;

    SettingsStore settings_;
    Renderer renderer_;
    TaskbarLocator locator_;
    Injector injector_;
    Helper32 helper32_;
    WinEvents winEvents_;
    Updater updater_;
    IpcServer ipc_{renderer_, settings_, locator_};
    widgets::WidgetHost widgets_;
    island::IslandHost island_;
    HotCorners hotCorners_;
    Overview overview_;
    Appearance appearance_;
};


std::wstring App::ExeDir() const {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring dir(path, n);
    size_t slash = dir.find_last_of(L"\\/");
    return slash == std::wstring::npos ? dir : dir.substr(0, slash);
}

bool App::Init(HINSTANCE hInst) {
    hInst_ = hInst;
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    const uint32_t instance = GetCurrentProcessId() * 2654435761u ^ (uint32_t)q.QuadPart;
    elevated_ = IsElevated();
    Log(L"MacWin %ls starting (pid %lu, instance %08X, %ls)", MACWIN_VERSION_W, GetCurrentProcessId(), instance,
        elevated_ ? L"administrator: elevated programs are animated too" : L"standard user");

    // Per-instance objects the DLLs watch: the shutdown event, and a mutex we hold for
    // our whole life - if we crash, it is abandoned and the DLLs shut down too. When we
    // are elevated, these (and the settings section) must still be readable from
    // ordinary programs, and must not be writable by them.
    SecurityAttributes eventSa(SharedObjectSddl(SharedObject::ShutdownEvent, elevated_));
    SecurityAttributes mutexSa(SharedObjectSddl(SharedObject::AliveMutex, elevated_));
    SecurityAttributes sectionSa(SharedObjectSddl(SharedObject::Settings, elevated_));
    wchar_t name[96];
    swprintf(name, 96, MACWIN_SHUTDOWN_EVENT_FMT, instance);
    shutdownEvent_ = CreateEventW(eventSa.get(), TRUE, FALSE, name);
    swprintf(name, 96, MACWIN_ALIVE_MUTEX_FMT, instance);
    aliveMutex_ = CreateMutexW(mutexSa.get(), TRUE, name);
    if (!shutdownEvent_ || !aliveMutex_) {
        Log(L"cannot create instance objects: %lu", GetLastError());
        return false;
    }

    if (!settings_.Create(instance, sectionSa.get())) {
        settings_.Load();
        i18n::Init(settings_.Get().language);
        i18n::Message(nullptr, i18n::T(L"host.error.sharedSettings"), MB_ICONERROR);
        return false;
    }
    bool loaded = settings_.Load();
    i18n::Init(settings_.Get().language);
    if (!loaded) {
        i18n::Message(nullptr, i18n::T(L"host.error.settingsFile"), MB_ICONERROR);
        return false;
    }

    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = MACWIN_HOST_WNDCLASS;
    RegisterClassExW(&wc);
    // A real (hidden) top-level window: message-only windows miss TaskbarCreated.
    // The title tells the settings app whether we run elevated.
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, MACWIN_HOST_WNDCLASS, elevated_ ? MACWIN_DISPLAY_NAME L" (administrator)" : MACWIN_DISPLAY_NAME,
                            WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hInst, this);
    if (!hwnd_) return false;
    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");
    reloadMsg_ = RegisterWindowMessageW(MACWIN_RELOAD_MESSAGE);
    quitMsg_ = RegisterWindowMessageW(MACWIN_QUIT_MESSAGE);
    cornersMsg_ = RegisterWindowMessageW(MACWIN_CORNERS_MESSAGE);
    updateMsg_ = RegisterWindowMessageW(kUpdateMessage);
    overviewMsg_ = RegisterWindowMessageW(MACWIN_OVERVIEW_MESSAGE);
    // Lower-integrity senders (every DLL, the settings app, Explorer's tray callbacks)
    // are blocked by UIPI while we are elevated, unless let through explicitly.
    ChangeWindowMessageFilterEx(hwnd_, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(hwnd_, WM_APP_TRAY, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(hwnd_, reloadMsg_, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(hwnd_, quitMsg_, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(hwnd_, taskbarCreatedMsg_, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(hwnd_, updateMsg_, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(hwnd_, overviewMsg_, MSGFLT_ALLOW, nullptr);

    settings_.SetIpcWindow(hwnd_);
    settings_.SetSystemAnimations(SystemAnimationsOn());
    settings_.Publish();
    powerNotify_[0] = RegisterPowerSettingNotification(hwnd_, &kEnergySaverStatus, DEVICE_NOTIFY_WINDOW_HANDLE);
    powerNotify_[1] = RegisterPowerSettingNotification(hwnd_, &kPowerSavingStatus, DEVICE_NOTIFY_WINDOW_HANDLE);

    if (!renderer_.Start()) {
        i18n::Message(nullptr, i18n::T(L"host.error.renderer"), MB_ICONERROR);
        return false;
    }
    if (!locator_.Start()) Log(L"locator: worker unavailable, using fallback dock positions");
    if (!winEvents_.Start({[this](HWND h) {
                          ipc_.Forget(h);
                          renderer_.Evict(h);
                          locator_.Forget(h);
                      },
                      [this] { locator_.Invalidate(); },
                      [this] {
                          if (!PostMessageW(hwnd_, WM_APP_FOREGROUND, 0, 0)) winEvents_.Consume();
                      }})) Log(L"windows: some event notifications are unavailable");

    if (!injector_.Start(ExeDir() + L"\\MacWinHook64.dll")) {
        i18n::Message(nullptr, i18n::T(L"host.error.hookDll"), MB_ICONERROR);
        return false;
    }
    injector_.BeginPreload();
    SetTimer(hwnd_, kPreloadTimer, 2000, nullptr);
    SetTimer(hwnd_, kGameTimer, 2000, nullptr);
    // 32-bit programs: MacWinHelper32.exe gets MacWinHook32.dll into them.
    helper32_.Start(ExeDir() + L"\\MacWinHelper32.exe", instance, hwnd_, WM_APP_HELPER_EXITED);

    if (!RegisterHotKey(hwnd_, kHotkeyQuit, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, VK_F12)) {
        Log(L"hotkey Ctrl+Alt+Shift+F12 unavailable: %lu", GetLastError());
    }

    iconOn_ = CreateAppIcon(GetSystemMetrics(SM_CXSMICON), true);
    iconOff_ = CreateAppIcon(GetSystemMetrics(SM_CXSMICON), false);
    AddTrayIcon();

    widgets_.Init(hwnd_, WM_APP_WIDGETS);
    ApplyWidgets();
    island_.Init(hwnd_, WM_APP_ISLAND);
    ApplyIsland();
    overview_.Init(hInst);
    hotCorners_.Init(hwnd_, WM_APP_HOT_CORNER);
    appearance_.Init(hwnd_, kAppearanceTimer, WM_APP_LOCATED);
    ApplyDesktop();
    appearance_.Apply(settings_.Get().appearance, settings_.Get().widgets.place);

    updater_.Start(hwnd_, WM_APP_UPDATE);
    SetTimer(hwnd_, kUpdateTimer, kFirstUpdateCheckMs, nullptr);
    std::wstring updatedFrom = updater_.UpdatedFrom();
    if (!updatedFrom.empty()) {
        Log(L"updated from %ls", updatedFrom.c_str());
        ShowBalloon(i18n::F(L"host.update.done.title", MACWIN_VERSION_W), i18n::T(L"host.update.done.text"),
                    BalloonAction::ReleaseNotes);
    }
    Log(L"ready");
    return true;
}

void App::BeginShutdown() {
    if (!closing_) {
        closing_ = true;
        settings_.PublishDisabled();
        appearance_.CancelChanges();
        widgets_.Stop();
        island_.Stop();
    }
    if (!widgets_.Busy() && !island_.Busy() && !appearance_.Busy()) DestroyWindow(hwnd_);
}

void App::Shutdown() {
    settings_.PublishDisabled();
    overview_.Close();
    hotCorners_.Stop();
    appearance_.Stop();
    for (HPOWERNOTIFY& h : powerNotify_) {
        if (h) UnregisterPowerSettingNotification(h);
        h = nullptr;
    }
    widgets_.Stop();
    island_.Stop();
    updater_.Stop();
    Log(L"shutting down");
    // No new animations from here on.
    winEvents_.Stop();
    // 2. Finish in-flight work: pending UIA lookups still dispatch, then every running
    //    genie tells its DLL to reveal / finish.
    locator_.Stop();
    renderer_.Stop();
    // 3. Tell every DLL to remove its hooks and unload itself, then drop the hook.
    if (shutdownEvent_) SetEvent(shutdownEvent_);
    helper32_.Stop();
    injector_.Stop();
    if (game_) CloseHandle(game_);
    if (trayAdded_) {
        NOTIFYICONDATAW nid = {sizeof(nid)};
        nid.hWnd = hwnd_;
        nid.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        trayAdded_ = false;
    }
    if (aliveMutex_) {
        ReleaseMutex(aliveMutex_);
        CloseHandle(aliveMutex_);
    }
    if (shutdownEvent_) CloseHandle(shutdownEvent_);
    if (iconOn_) DestroyIcon(iconOn_);
    if (iconOff_) DestroyIcon(iconOff_);
    Log(L"bye");
}

void App::AddTrayIcon() {
    NOTIFYICONDATAW nid = {sizeof(nid)};
    nid.hWnd = hwnd_;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = settings_.Get().enabled ? iconOn_ : iconOff_;
    wcsncpy(nid.szTip, i18n::T(settings_.Get().enabled ? L"host.tray.tooltip.on" : L"host.tray.tooltip.off").c_str(),
            ARRAYSIZE(nid.szTip) - 1);
    trayAdded_ = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nid);
}

void App::UpdateTrayIcon() {
    NOTIFYICONDATAW nid = {sizeof(nid)};
    nid.hWnd = hwnd_;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_TIP;
    nid.hIcon = settings_.Get().enabled ? iconOn_ : iconOff_;
    wcsncpy(nid.szTip, i18n::T(settings_.Get().enabled ? L"host.tray.tooltip.on" : L"host.tray.tooltip.off").c_str(),
            ARRAYSIZE(nid.szTip) - 1);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

// A Windows notification from the tray icon; a click on it does `action`.
void App::ShowBalloon(const std::wstring& title, const std::wstring& text, BalloonAction action) {
    NOTIFYICONDATAW nid = {sizeof(nid)};
    nid.hWnd = hwnd_;
    nid.uID = 1;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
    wcsncpy(nid.szInfoTitle, title.c_str(), ARRAYSIZE(nid.szInfoTitle) - 1);
    wcsncpy(nid.szInfo, text.c_str(), ARRAYSIZE(nid.szInfo) - 1);
    if (Shell_NotifyIconW(NIM_MODIFY, &nid)) balloon_ = action;
}

// ---------------------------------------------------------------------------
// Updates (the logic is in updater.cpp; this is the user's side of it)
// ---------------------------------------------------------------------------

void App::OnUpdateEvent(WPARAM event) {
    if (event == Updater::kInstallerReady) {
        if (updater_.Status() != L"downloading" || updater_.InstallerPath().empty()) return;
        const auto& s = settings_.Get();
        const bool install = MayInstallUpdate(updater_.Available().version, manualInstall_, s.updateCheck,
                                              s.updateAutoInstall);
        manualInstall_.clear();
        if (install) RunInstaller();
        updater_.ReleaseInstaller(!install);
        return;
    }
    if (updater_.Status() == L"failedInstall") manualInstall_.clear();
    if (updater_.Status() != L"available") return;
    if (settings_.Get().updateCheck && settings_.Get().updateAutoInstall) {
        updater_.Download();
    } else if (updater_.ShouldNotify()) {
        Release r = updater_.Available();
        ShowBalloon(i18n::F(L"host.update.available.title", r.version), i18n::T(L"host.update.available.text"),
                    BalloonAction::UpdateDialog);
    }
}

// "MacWin X is available": [Install now] [What's new] [Later].
void App::ShowUpdateDialog() {
    Release r = updater_.Available();
    if (r.version.empty()) return;
    std::wstring heading = i18n::F(L"host.update.dialog.heading", r.version);
    std::wstring text = i18n::F(L"host.update.dialog.text", MACWIN_VERSION_W);
    const int kInstall = 100, kNotes = 101, kLater = 102;
    TASKDIALOG_BUTTON buttons[] = {
        {kInstall, i18n::T(L"host.update.dialog.install").c_str()},
        {kNotes, i18n::T(L"host.update.dialog.whatsNew").c_str()},
        {kLater, i18n::T(L"host.update.dialog.later").c_str()},
    };
    TASKDIALOGCONFIG tdc = {sizeof(tdc)};
    tdc.hwndParent = nullptr;
    tdc.hInstance = hInst_;
    tdc.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION |
                  (i18n::IsRightToLeft() ? TDF_RTL_LAYOUT : 0);
    tdc.pszWindowTitle = i18n::T(L"host.update.dialog.title").c_str();
    tdc.hMainIcon = iconOn_;
    tdc.dwFlags |= TDF_USE_HICON_MAIN;
    tdc.pszMainInstruction = heading.c_str();
    tdc.pszContent = text.c_str();
    tdc.cButtons = ARRAYSIZE(buttons);
    tdc.pButtons = buttons;
    tdc.nDefaultButton = kInstall;
    int pressed = 0;
    SetForegroundWindow(hwnd_);
    if (FAILED(TaskDialogIndirect(&tdc, &pressed, nullptr, nullptr))) return;
    if (pressed == kInstall) StartUpdate();
    else if (pressed == kNotes) OpenAsUser(r.notesUrl.empty() ? kReleasesUrl : r.notesUrl);
}

void App::StartUpdate() {
    std::wstring status = updater_.Status();
    if (status != L"available" && status != L"failedInstall") return;
    manualInstall_ = updater_.Available().version;
    if (manualInstall_.empty()) return;
    updater_.Download();
}

// Runs the verified installer. It stops this MacWin, replaces the files and starts the
// new version itself (silent: a progress window only; fully automatic: nothing at all).
void App::RunInstaller() {
    std::wstring path = updater_.InstallerPath();
    if (path.empty()) {
        Log(L"update: no verified installer to run");
        updater_.SetFailed();
        return;
    }
    // A silent install shows nothing when it fails: its log says why.
    std::wstring args = settings_.Get().updateAutoInstall ? L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART"
                                                          : L"/SILENT /SUPPRESSMSGBOXES /NORESTART";
    args += L" /LOG=\"" + LocalDataDir() + L"\\updates\\install.log\"";
    SHELLEXECUTEINFOW sei = {sizeof(sei)};
    sei.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = elevated_ ? L"open" : L"runas";   // the installer needs administrator rights
    sei.lpFile = path.c_str();
    sei.lpParameters = args.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (!updater_.SetInstalling()) {
        Log(L"update: cannot record installation state, launch cancelled");
        return;
    }
    if (ShellExecuteExW(&sei)) {
        Log(L"update: installer started");
        updater_.ObserveInstaller(sei.hProcess);
        return;
    }
    DWORD err = GetLastError();
    Log(L"update: installer did not start: %lu", err);
    updater_.SetFailed();
    if (err != ERROR_CANCELLED) i18n::Message(nullptr, i18n::T(L"host.update.failed"), MB_ICONWARNING);
}

bool App::SaveSettings(bool fromWidget) {
    HostSettings before = settings_.Baseline();
    const auto submitted = settings_.Get().widgets;
    if (settings_.Save()) {
        // A concurrent settings editor may have merged another change into this gesture.
        ApplyChanges(before, fromWidget && settings_.Get().widgets == submitted);
        return true;
    }
    ShowBalloon(MACWIN_DISPLAY_NAME, i18n::T(L"host.error.settingsWrite"), BalloonAction::None);
    return false;
}

// The widgets get their settings and texts as a copy: their thread never reads ours.
void App::ApplyWidgets() {
    widgets::Config config = settings_.Get().widgets;
    config.youtube = settings_.Get().island.youtube;   // one choice for the island and the widget
    widgets_.Apply(config, i18n::All(L"host.widgets."), i18n::LocaleName(), i18n::IsRightToLeft());
}

// The island too gets a copy, and its texts.
void App::ApplyIsland() {
    island_.Apply(settings_.Get().island, i18n::All(L"host.island."), i18n::IsRightToLeft());
}

void App::OnIslandRequest(WPARAM request, LPARAM lp) {
    if (request == island::kOpen) {
        std::unique_ptr<std::wstring> target((std::wstring*)lp);
        OpenAsUser(*target);
    }
}

// Hot corners, the overview's shortcut and the appearance schedule follow the settings.
void App::ApplyDesktop() {
    const HostSettings& s = settings_.Get();
    hotCorners_.Apply(s.desktop);
    UnregisterHotKey(hwnd_, kHotkeyOverview);
    overviewRegistered_ = s.desktop.overviewHotkey &&
        RegisterHotKey(hwnd_, kHotkeyOverview, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_UP);
    if (s.desktop.overviewHotkey && !overviewRegistered_) {
        Log(L"hotkey Ctrl+Alt+Up unavailable: %lu", GetLastError());
        ShowBalloon(MACWIN_DISPLAY_NAME, i18n::T(L"host.error.overviewHotkey"), BalloonAction::None);
    }
}

void App::ToggleOverview() {
    overview_.Toggle(!settings_.ReduceMotion());
}

void App::OnHotCorner(CornerAction action, POINT pt) {
    // A game or a video full screen: its pointer in a corner means nothing to us.
    if (HotCorners::FullScreenAppRunning(pt)) return;
    if (action == CornerAction::Overview) {
        ToggleOverview();
        return;
    }
    overview_.Close();
    HotCorners::Perform(action, hwnd_);
}

void App::OnPowerSetting(const POWERBROADCAST_SETTING* setting) {
    if (setting->DataLength < sizeof(DWORD)) return;
    const DWORD value = *(const DWORD*)setting->Data;
    if (IsEqualGUID(setting->PowerSetting, kEnergySaverStatus)) energySaver_ = value != 0;
    else if (IsEqualGUID(setting->PowerSetting, kPowerSavingStatus)) batterySaver_ = value != 0;
    else return;
    const bool on = energySaver_ || batterySaver_;
    Log(L"settings: Windows energy saver %ls", on ? L"on" : L"off");
    settings_.SetEnergySaver(on);
    settings_.Publish();
    if (!settings_.SwitchingEnabled()) renderer_.SwitchTo({});
}

void App::OnWidgetRequest(WPARAM request, LPARAM lp) {
    switch (request) {
        case widgets::kEdited: {
            // Dragged, resized or removed on the desktop: saved, not sent back (the widgets
            // are already like that).
            std::unique_ptr<std::vector<widgets::Item>> items((std::vector<widgets::Item>*)lp);
            settings_.Get().widgets.items = *items;
            if (!SaveSettings(true)) ApplyWidgets();
            break;
        }
        case widgets::kOpen: {
            std::unique_ptr<std::wstring> target((std::wstring*)lp);
            OpenAsUser(*target);
            break;
        }
        case widgets::kOpenSettings:
            OpenSettingsApp(L"widgets");
            break;
        case widgets::kHideAll:
            settings_.Get().widgets.show = false;
            SaveSettings();
            break;
    }
}

// The DLLs cut a window's corners when it moves or resizes; after a settings change every
// window is asked to do it now (or to drop the corners). Windows without the DLL ignore it.
void App::RefreshWindowCorners() {
    if (!cornersMsg_) return;
    EnumWindows(
        [](HWND h, LPARAM lp) -> BOOL {
            if (IsWindowVisible(h)) PostMessageW(h, (UINT)lp, 0, 0);
            return TRUE;
        },
        (LPARAM)cornersMsg_);
}

// Opens a program or file as the signed-in user. While we are elevated, a plain
// ShellExecute would start it elevated too; Explorer starts it with its own token.
void App::OpenAsUser(const std::wstring& path) {
    if (elevated_) {
        wchar_t windir[MAX_PATH];
        UINT n = GetWindowsDirectoryW(windir, MAX_PATH);
        std::wstring explorer = std::wstring(windir, n) + L"\\explorer.exe";
        std::wstring arg = L"\"" + path + L"\"";
        ShellExecuteW(nullptr, L"open", explorer.c_str(), arg.c_str(), nullptr, SW_SHOWNORMAL);
    } else {
        ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

void App::OpenSettingsApp(const wchar_t* page) {
    std::wstring exe = ExeDir() + L"\\MacWin.Settings.exe";
    // No settings app next to us (e.g. a bare build): fall back to the file itself.
    if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) {
        OpenAsUser(settings_.Path());
        return;
    }
    if (page) {
        // Explorer can't pass arguments on, so a page needs the user's own token.
        std::wstring args = std::wstring(L"--page ") + page;
        if (!elevated_) {
            ShellExecuteW(nullptr, L"open", exe.c_str(), args.c_str(), nullptr, SW_SHOWNORMAL);
            return;
        }
        if (RunAsShellUser(exe, args)) return;
    }
    OpenAsUser(exe);
}

// The settings app saved settings.json. A change to where the DLL may load also
// re-runs the preload, so programs that are already running get it right away.
void App::ReloadSettings() {
    HostSettings before = settings_.Get();
    if (settings_.Load()) ApplyChanges(before);
}

void App::ApplyChanges(const HostSettings& before, bool fromWidget) {
    const HostSettings& after = settings_.Get();
    SettingsChanges change(before, after);
    if (change.language) i18n::Init(after.language);
    if (change.publish) settings_.Publish();
    if (change.frames || !settings_.SwitchingEnabled()) renderer_.SwitchTo({});
    if (change.tray) UpdateTrayIcon();
    if (change.frames) RefreshWindowCorners();
    if (change.widgets && (!fromWidget || change.language || before.island.youtube != after.island.youtube))
        ApplyWidgets();
    if (change.island) ApplyIsland();
    if (change.desktop) ApplyDesktop();
    if (change.appearance) appearance_.Apply(after.appearance, after.widgets.place);
    if (after.updateCheck && !before.updateCheck) updater_.Check(false);
    // Switched to automatic installs while a found version waits: get it now.
    if (after.updateAutoInstall && !before.updateAutoInstall) OnUpdateEvent(Updater::kStateChanged);
    if (change.policy) {
        injector_.BeginPreload();
        SetTimer(hwnd_, kPreloadTimer, 2000, nullptr);
        helper32_.Rescan();
    }
}

void App::OnForeground() {
    const Activation change = winEvents_.Consume();
    if (!change.sequence) return;
    if (settings_.Get().island.followActive) island_.ForegroundChanged();
    const auto& id = change.target;
    HWND h = id.hwnd;
    auto reject = [&](const wchar_t* reason) {
        if (h) TraceSwitch(change.sequence, id.pid, reason);
        renderer_.SwitchTo({});
    };
    if (!h || !id.Current() || GetForegroundWindow() != h || !change.source.Current()) return reject(L"stale");
    if (game_ || !settings_.AllowsActivation(id.pid)) return reject(L"policy");
    if (renderer_.IsActive(h) || renderer_.IsActive(change.source.hwnd) ||
        IsIconic(change.source.hwnd) || !IsWindowVisible(change.source.hwnd)) return reject(L"lifecycle");
    DWORD cloak = 0;
    if (!IsWindowVisible(h) || IsIconic(h) ||
        (GetWindowLongW(h, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE)) ||
        FAILED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof(cloak))) || cloak)
        return reject(L"hidden");
    SwitchCue cue;
    cue.change = change;
    if (!GetWindowRect(h, &cue.window) || (!RegionScreenRect(h, &cue.frame) &&
        FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &cue.frame, sizeof(cue.frame)))))
        return reject(L"bounds");
    MONITORINFO mi = {sizeof(mi)};
    if (!GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONULL), &mi) ||
        (EqualRect(&cue.frame, &mi.rcMonitor) && !IsZoomed(h)) ||
        cue.frame.right - cue.frame.left < 64 || cue.frame.bottom - cue.frame.top < 48)
        return reject(L"surface");
    const auto& g = settings_.Get().genie;
    cue.scale = WindowCorners(h, cue.radius, cue.smoothing);
    cue.style = g.openEffect == MW_EFFECT_SHATTER ? kGenieShatter :
                g.openEffect == MW_EFFECT_FRAGMENTS ? kGenieFragments :
                g.openEffect == MW_EFFECT_ZOOM ? kGenieZoom :
                g.openEffect == MW_EFFECT_SYSTEM ? -1 : g.style;
    cue.color = GetSysColor(COLOR_HIGHLIGHT);
    DWORD color;
    BOOL opaque;
    if (SUCCEEDED(DwmGetColorizationColor(&color, &opaque)))
        cue.color = RGB((color >> 16) & 255, (color >> 8) & 255, color & 255);
    renderer_.SwitchTo(cue);
}

void App::CheckGame() {
    if (game_) {
        if (WaitForSingleObject(game_, 0) != WAIT_OBJECT_0) return;
        CloseHandle(game_);
        game_ = nullptr;
        injector_.SetPaused(false);
        injector_.BeginPreload();
        SetTimer(hwnd_, kPreloadTimer, 2000, nullptr);
        return;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    mw::ImageNames names;
    if (!mw::ProcessImageNames(pid, &names) || !IsLauncherGame(names)) return;
    game_ = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (game_) {
        renderer_.SwitchTo({});
        injector_.SetPaused(true);
    }
}

void App::ShowMenu() {
    const HostSettings& s = settings_.Get();
    HMENU menu = CreatePopupMenu();
    // Right-to-left languages: items aligned and read from the right.
    const UINT rtl = i18n::IsRightToLeft() ? MFT_RIGHTORDER | MFT_RIGHTJUSTIFY : 0;
    AppendMenuW(menu, MF_STRING | rtl, ID_SETTINGS, i18n::T(L"host.menu.settings").c_str());
    SetMenuDefaultItem(menu, ID_SETTINGS, FALSE);
    std::wstring status = updater_.Status();
    if (status == L"available" || status == L"failedInstall") {
        std::wstring update = i18n::F(L"host.menu.update", updater_.Available().version);
        AppendMenuW(menu, MF_STRING | rtl, ID_UPDATE, update.c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | rtl | (s.enabled ? MF_CHECKED : 0), ID_ENABLED, i18n::T(L"host.menu.enabled").c_str());
    if (!s.widgets.items.empty()) {
        AppendMenuW(menu, MF_STRING | rtl | (s.widgets.show ? MF_CHECKED : 0), ID_WIDGETS,
                    i18n::T(L"host.menu.widgets").c_str());
    }
    std::wstring overview = i18n::T(L"host.menu.overview");
    if (overviewRegistered_) overview += L"\tCtrl+Alt+\x2191";
    AppendMenuW(menu, MF_STRING | rtl, ID_OVERVIEW, overview.c_str());
    AppendMenuW(menu, MF_STRING | rtl | (s.devMode ? MF_CHECKED : 0), ID_DEVMODE, i18n::T(L"host.menu.testMode").c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | rtl, ID_OPEN_LOG, i18n::T(L"host.menu.openLog").c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    std::wstring quit = i18n::T(L"host.menu.quit") + L"\tCtrl+Alt+Shift+F12";
    AppendMenuW(menu, MF_STRING | rtl, ID_QUIT, quit.c_str());

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);   // required so the menu closes when clicking elsewhere
    UINT flags = TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY | (i18n::IsRightToLeft() ? TPM_LAYOUTRTL : 0);
    UINT cmd = TrackPopupMenu(menu, flags, pt.x, pt.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    PostMessageW(hwnd_, WM_NULL, 0, 0);

    HostSettings& m = settings_.Get();
    switch (cmd) {
        case ID_SETTINGS:
            OpenSettingsApp();
            break;
        case ID_ENABLED:
            m.enabled = !m.enabled;
            SaveSettings();
            break;
        case ID_WIDGETS:
            m.widgets.show = !m.widgets.show;
            SaveSettings();
            break;
        case ID_OVERVIEW:
            ToggleOverview();
            break;
        case ID_DEVMODE:
            m.devMode = !m.devMode;
            SaveSettings();
            break;
        case ID_OPEN_LOG:
            OpenAsUser(LogPath());
            break;
        case ID_UPDATE:
            ShowUpdateDialog();
            break;
        case ID_QUIT:
            BeginShutdown();
            break;
    }
}

LRESULT CALLBACK App::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        ((App*)cs->lpCreateParams)->hwnd_ = hwnd;
    }
    App* app = (App*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    return app ? app->Handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT App::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_APP_LOCATED) {
        if (wp == 1) appearance_.OnSwitched();
        else appearance_.OnLocated(lp);
        if (closing_) BeginShutdown();
        return 0;
    }
    if (msg == WM_APP_FOREGROUND) {
        if (!closing_) OnForeground();
        return 0;
    }
    // Continue dispatching while the workers release their own windows and COM
    // resources. A late settings reload must not restart them during shutdown.
    if ((msg == WM_APP_WIDGETS || msg == WM_APP_ISLAND) && (wp == kWorkerReady || wp == kWorkerDone)) {
        if (msg == WM_APP_WIDGETS) widgets_.OnMessage(wp, lp);
        else island_.OnMessage(wp, lp);
        if (closing_) BeginShutdown();
        return 0;
    }
    if (closing_) {
        if (msg == WM_COPYDATA) return MW_REPLY_FAIL;
        if (msg == WM_APP_WIDGETS && wp == widgets::kEdited) delete (std::vector<widgets::Item>*)lp;
        if ((msg == WM_APP_WIDGETS && wp == widgets::kOpen) || (msg == WM_APP_ISLAND && wp == island::kOpen))
            delete (std::wstring*)lp;
        if (msg == WM_APP_WIDGETS || msg == WM_APP_ISLAND || msg == WM_APP_UPDATE || msg == WM_APP_TRAY ||
            msg == WM_APP_HELPER_EXITED || msg == WM_APP_HOT_CORNER || msg == WM_POWERBROADCAST ||
            msg == WM_SETTINGCHANGE || msg == WM_TIMER || msg == reloadMsg_ || msg == updateMsg_ ||
            msg == overviewMsg_ || msg == taskbarCreatedMsg_) return 0;
    }
    if (msg == taskbarCreatedMsg_ && msg) {
        // Explorer restarted: new tray, new taskbar buttons.
        renderer_.SwitchTo({});
        winEvents_.Reset();
        AddTrayIcon();
        locator_.Invalidate();
        return 0;
    }
    if (msg == reloadMsg_ && msg) {
        ReloadSettings();
        return 0;
    }
    if (msg == quitMsg_ && msg) {
        Log(L"quit requested");
        BeginShutdown();
        return 0;
    }
    if (msg == overviewMsg_ && msg) {
        ToggleOverview();
        return 0;
    }
    if (msg == updateMsg_ && msg) {
        if (wp == 1) updater_.Check(true);
        else if (wp == 2) StartUpdate();
        return 0;
    }
    switch (msg) {
        case WM_COPYDATA:
            return ipc_.Handle((const COPYDATASTRUCT*)lp);
        case WM_APP_HELPER_EXITED:
            helper32_.OnExited();
            return 0;
        case WM_APP_UPDATE:
            OnUpdateEvent(wp);
            return 0;
        case WM_APP_WIDGETS:
            OnWidgetRequest(wp, lp);
            return 0;
        case WM_APP_ISLAND:
            OnIslandRequest(wp, lp);
            return 0;
        case WM_APP_HOT_CORNER:
            OnHotCorner((CornerAction)wp, POINT{(short)LOWORD(lp), (short)HIWORD(lp)});
            return 0;
        case WM_POWERBROADCAST:
            if (wp == PBT_POWERSETTINGCHANGE) OnPowerSetting((const POWERBROADCAST_SETTING*)lp);
            else if (wp == PBT_APMRESUMEAUTOMATIC) appearance_.Check();   // timers don't run while asleep
            return TRUE;
        case WM_TIMECHANGE:
            appearance_.Check();
            return 0;
        case WM_APP_TRAY:
            switch (LOWORD(lp)) {
                case NIN_SELECT:
                case NIN_KEYSELECT:
                    OpenSettingsApp();   // left click: the settings window
                    break;
                case WM_CONTEXTMENU:
                    ShowMenu();          // right click: the quick menu
                    break;
                case NIN_BALLOONUSERCLICK: {
                    BalloonAction action = balloon_;
                    balloon_ = BalloonAction::None;
                    if (action == BalloonAction::UpdateDialog) ShowUpdateDialog();
                    else if (action == BalloonAction::ReleaseNotes) OpenAsUser(kReleasesUrl);
                    break;
                }
                case NIN_BALLOONTIMEOUT:
                    balloon_ = BalloonAction::None;
                    break;
            }
            return 0;
        case WM_TIMER:
            if (wp == kPreloadTimer) {
                KillTimer(hwnd_, kPreloadTimer);
                injector_.EndPreload();
            } else if (wp == kGameTimer) {
                CheckGame();
            } else if (wp == kAppearanceTimer) {
                appearance_.Check();
            } else if (wp == kUpdateTimer) {
                SetTimer(hwnd_, kUpdateTimer, kUpdateCheckEveryMs, nullptr);
                if (settings_.Get().updateCheck) updater_.Check(false);
            }
            return 0;
        case WM_HOTKEY:
            if (wp == kHotkeyQuit) {
                Log(L"emergency hotkey: quitting");
                BeginShutdown();
            } else if (wp == kHotkeyOverview) {
                ToggleOverview();
            }
            return 0;
        case WM_SETTINGCHANGE:
            if (wp == SPI_SETCLIENTAREAANIMATION) {
                // Windows' animation effects switched: the DLLs follow at once.
                bool on = SystemAnimationsOn();
                Log(L"settings: Windows animation effects %ls", on ? L"on" : L"off");
                settings_.SetSystemAnimations(on);
                if (!on) renderer_.SwitchTo({});
                settings_.Publish();
            }
            [[fallthrough]];
        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
            locator_.Invalidate();
            break;
        case WM_QUERYENDSESSION:
            return TRUE;
        case WM_ENDSESSION:
            if (wp) BeginShutdown();
            return 0;
        case WM_CLOSE:
            BeginShutdown();
            return 0;
        case WM_DESTROY:
            UnregisterHotKey(hwnd_, kHotkeyQuit);
            UnregisterHotKey(hwnd_, kHotkeyOverview);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

// Setup must not close a development copy or a window in a different installation.
bool InstalledImage(HANDLE process, const std::wstring& directory, const wchar_t* name) {
    wchar_t image[MAX_PATH];
    DWORD length = ARRAYSIZE(image);
    return QueryFullProcessImageNameW(process, 0, image, &length) &&
           maintenance::MatchesImage(directory, std::wstring(image, length), name);
}

// The settings window flushes its editor on WM_CLOSE. If that is cancelled,
// a modal dialog is open, or termination cannot be confirmed, leave the files alone.
bool CloseInstalledSettings(const std::wstring& directory) {
    HANDLE single = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\MacWin_SettingsApp_v1");
    if (!single) return GetLastError() == ERROR_FILE_NOT_FOUND;
    struct Search {
        const std::wstring& directory;
        HANDLE process = nullptr;
    } search{directory};
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        if (!IsWindowVisible(window) || !IsWindowEnabled(window) || GetWindow(window, GW_OWNER) ||
            (GetWindowLongW(window, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE))) return TRUE;
        auto& state = *reinterpret_cast<Search*>(data);
        DWORD pid = 0;
        if (!GetWindowThreadProcessId(window, &pid) || !pid) return TRUE;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
        if (!process) return TRUE;
        DWORD current = 0;
        if (InstalledImage(process, state.directory, MACWIN_SETTINGS_EXE) &&
            GetWindowThreadProcessId(window, &current) && current == pid && PostMessageW(window, WM_CLOSE, 0, 0)) {
            state.process = process;
            return FALSE;
        }
        CloseHandle(process);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    CloseHandle(single);
    if (!search.process) return false;
    bool closed = WaitForSingleObject(search.process, 15000) == WAIT_OBJECT_0;
    CloseHandle(search.process);
    return closed;
}

// --quit: asks a running instance (possibly elevated) to shut down and waits for it.
int QuitRunning(const std::wstring& directory = {}) {
    HWND running = FindWindowW(MACWIN_HOST_WNDCLASS, nullptr);
    if (!running) return directory.empty() || CloseInstalledSettings(directory) ? 0 : 1;
    DWORD pid = 0;
    if (!GetWindowThreadProcessId(running, &pid) || !pid) return 1;
    HANDLE h = OpenProcess(SYNCHRONIZE | (directory.empty() ? 0 : PROCESS_QUERY_LIMITED_INFORMATION), FALSE, pid);
    if (!directory.empty()) {
        DWORD current = 0;
        if (!h || !InstalledImage(h, directory, L"MacWin.exe") || !CloseInstalledSettings(directory) ||
            !GetWindowThreadProcessId(running, &current) || current != pid) {
            if (h) CloseHandle(h);
            return 1;
        }
    }
    // The host owns the single-instance mutex until shutdown finishes. An
    // unelevated caller may be allowed to wait on it but not on the process.
    bool mutex = !h;
    if (mutex) h = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, MACWIN_SINGLE_INSTANCE);
    UINT quit = RegisterWindowMessageW(MACWIN_QUIT_MESSAGE);
    if (!quit || !PostMessageW(running, quit, 0, 0)) {
        if (h) CloseHandle(h);
        return 1;
    }
    if (!h) return 1;   // shutdown requested, but completion cannot be confirmed
    DWORD result = WaitForSingleObject(h, 15000);
    bool finished = result == WAIT_OBJECT_0 || (mutex && result == WAIT_ABANDONED);
    if (mutex && finished) ReleaseMutex(h);
    CloseHandle(h);
    return finished ? 0 : result == WAIT_TIMEOUT ? 2 : 1;
}

// --overview: shows (or hides) the running instance's window overview.
int ShowOverview() {
    if (HWND running = FindWindowW(MACWIN_HOST_WNDCLASS, nullptr)) {
        PostMessageW(running, RegisterWindowMessageW(MACWIN_OVERVIEW_MESSAGE), 0, 0);
    }
    return 0;
}

// --configure key=value ...: edits settings.json (used by the installer), and tells a
// running instance to reload it.
int Configure(const std::vector<std::wstring>& args) {
    SettingsStore store;
    store.InitPath();
    if (!store.Load()) return 1;
    HostSettings& s = store.Get();
    for (const std::wstring& a : args) {
        size_t eq = a.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = a.substr(0, eq);
        bool on = a.substr(eq + 1) == L"1" || a.substr(eq + 1) == L"true";
        if (key == L"devMode") s.devMode = on;
        else if (key == L"enabled") s.enabled = on;
        else if (key == L"updateCheck") s.updateCheck = on;
        else if (key == L"updateAutoInstall") s.updateAutoInstall = on;
    }
    if (!store.Save()) return 1;
    if (HWND running = FindWindowW(MACWIN_HOST_WNDCLASS, nullptr)) {
        PostMessageW(running, RegisterWindowMessageW(MACWIN_RELOAD_MESSAGE), 0, 0);
    }
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    // DLLs only from System32 and next to MacWin.exe: nothing planted in the current
    // directory or on PATH is ever loaded.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // The main thread reads windows' AppUserModelIDs (shell property stores): COM.
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    std::vector<std::wstring> args;
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
        LocalFree(argv);
    }
    auto has = [&](const wchar_t* flag) {
        for (const std::wstring& a : args) {
            if (a == flag) return true;
        }
        return false;
    };

    auto value = [&](const wchar_t* flag) {
        for (size_t i = 0; i + 1 < args.size(); ++i) {
            if (args[i] == flag) return args[i + 1];
        }
        return std::wstring();
    };

    if (has(L"--prepare-install")) {
        auto directory = value(L"--prepare-install");
        return directory.empty() ? 1 : QuitRunning(directory);
    }
    if (has(L"--query-updates")) {
        using Choice = SettingsStore::UpdateChoice;
        if (!maintenance::SameProfile(CurrentUserSid(), SessionUserSid(false))) return (int)Choice::Unknown;
        const auto folder = RoamingDataDir();
        if (folder.empty()) return (int)Choice::Unknown;
        return (int)SettingsStore(folder + L"\\settings.json").ReadUpdateChoice();
    }
    if (has(L"--same-profile"))
        return maintenance::SameProfile(CurrentUserSid(), SessionUserSid(false)) ? 0 : 1;
    if (has(L"--quit")) return QuitRunning();
    if (has(L"--overview")) return ShowOverview();
    if (has(L"--widget-snapshot")) {
        return widgets::WidgetSnapshot(value(L"--widget-snapshot"), value(L"--lang"), value(L"--theme") == L"dark");
    }
    if (has(L"--island-snapshot")) return island::IslandSnapshot(value(L"--island-snapshot"), value(L"--lang"));
    if (has(L"--install-task")) return InstallTask(!has(L"--no-logon"));
    if (has(L"--remove-task")) return RemoveTask();
    if (has(L"--configure")) return Configure(args);

    const bool fromTask = has(L"--task");
    const bool elevated = IsElevated();
    // The installed copy, started normally (Start menu, settings app): hand over to the
    // scheduled task, which runs us elevated without a UAC prompt.
    if (!elevated && !fromTask && IsInSecureLocation() && TaskExists() && RunTask()) return 0;
    if (elevated && !IsInSecureLocation()) {
        SettingsStore store;
        store.InitPath();
        store.Load();
        i18n::Init(store.Get().language);
        i18n::Message(nullptr, i18n::T(L"host.error.elevatedOutside"), MB_ICONWARNING);
        return 1;
    }

    // One instance per session. An elevated instance's mutex can't even be opened from
    // a standard one (access denied), which means the same.
    HANDLE single = CreateMutexW(nullptr, TRUE, MACWIN_SINGLE_INSTANCE);
    DWORD singleErr = GetLastError();
    if (!single || singleErr == ERROR_ALREADY_EXISTS || FindWindowW(MACWIN_HOST_WNDCLASS, nullptr)) {
        if (single) CloseHandle(single);
        if (fromTask) return 0;
        // Started again (Start menu, a desktop shortcut): show the settings instead.
        wchar_t exe[MAX_PATH];
        DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring dir(exe, n);
        dir = dir.substr(0, dir.find_last_of(L'\\'));
        std::wstring settingsApp = dir + L"\\MacWin.Settings.exe";
        if (GetFileAttributesW(settingsApp.c_str()) == INVALID_FILE_ATTRIBUTES ||
            (INT_PTR)ShellExecuteW(nullptr, L"open", settingsApp.c_str(), nullptr, nullptr, SW_SHOWNORMAL) <= 32) {
            SettingsStore store;
            store.InitPath();
            store.Load();
            i18n::Init(store.Get().language);
            i18n::Message(nullptr, i18n::T(L"host.alreadyRunning"), MB_ICONINFORMATION);
        }
        return 0;
    }

    LogInit(has(L"--trace-animations"));
    InstallCrashHandler();
    App app;
    int code = 0;
    if (app.Init(hInst)) {
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    } else {
        code = 1;
    }
    app.Shutdown();
    LogClose();
    if (single) CloseHandle(single);
    return code;
}
