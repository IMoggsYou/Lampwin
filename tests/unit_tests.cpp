// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

// Unit tests for the pure parts of MacWin (no framework: CTest runs this exe, a
// non-zero exit code is a failure). Build: cmake --build --preset x64; run: ctest --test-dir build/x64

#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string>
#include <vector>
#include <fstream>
#include <filesystem>
#include "common/strutil.h"
#include "common/corner_region.h"
#include "host/activation.h"
#include "host/build_channel.h"
#include "host/island/island_notes.h"
#include "host/island/island_sources.h"
#include "host/pending_lookup.h"
#include "host/render/device_retry.h"
#include "host/render/present_stats.h"
#include "host/render/capture_alpha.h"
#include "host/desktop/sun.h"
#include "host/desktop/overview.h"
#include "host/i18n.h"
#include "host/render/genie_effect.h"
#include "host/json.h"
#include "host/maintenance.h"
#include "host/settings_store.h"
#include "host/window_worker.h"
#include "host/updater.h"
#include "host/update_transfer.h"
#include "host/widgets/location.h"
#include "host/widgets/media.h"
#include "host/widgets/weather.h"
#include "host/widgets/widget_layout.h"

namespace {

int g_failures = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            ++g_failures;                                                 \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                 \
    } while (0)

void TestUpdateTransfer() {
    HANDLE cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    CHECK(cancel);
    if (!cancel) return;
    for (int i = 0; i < 32; ++i) {
        auto* transfer = new UpdateTransfer;
        const auto context = reinterpret_cast<DWORD_PTR>(transfer);
        auto complete = [&](DWORD status, void* data = nullptr, DWORD size = 0) {
            UpdateTransfer::Callback(nullptr, context, status, data, size);
        };
        complete(WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE);
        CHECK(transfer->Wait(cancel, WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE));
        complete(WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE);
        CHECK(transfer->Wait(cancel, WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE));
        complete(WINHTTP_CALLBACK_STATUS_READ_COMPLETE, transfer->buffer, sizeof(transfer->buffer));
        CHECK(transfer->Wait(cancel, WINHTTP_CALLBACK_STATUS_READ_COMPLETE) && transfer->bytes == sizeof(transfer->buffer));
        WINHTTP_ASYNC_RESULT failure = {API_READ_DATA, ERROR_WINHTTP_CONNECTION_ERROR};
        if (i % 2) {
            complete(WINHTTP_CALLBACK_STATUS_REQUEST_ERROR, &failure, sizeof(failure));
            CHECK(!transfer->Wait(cancel, WINHTTP_CALLBACK_STATUS_READ_COMPLETE) &&
                  GetLastError() == ERROR_WINHTTP_CONNECTION_ERROR);
        } else {
            std::thread stop([&] { SetEvent(cancel); });
            CHECK(!transfer->Wait(cancel, WINHTTP_CALLBACK_STATUS_READ_COMPLETE) &&
                  GetLastError() == ERROR_OPERATION_ABORTED);
            stop.join();
            // A completion can arrive after the worker has given up its wait.
            complete(WINHTTP_CALLBACK_STATUS_READ_COMPLETE, transfer->buffer, 1);
            CHECK(!transfer->Wait(cancel, WINHTTP_CALLBACK_STATUS_READ_COMPLETE));
            ResetEvent(cancel);
        }
        complete(WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING);
    }
    CloseHandle(cancel);
}

void TestInstallerExit() {
    namespace fs = std::filesystem;
    wchar_t temp[MAX_PATH], file[MAX_PATH], exe[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH) || !GetTempPathW(MAX_PATH, temp) ||
        !GetTempFileNameW(temp, L"mwu", 0, file)) {
        CHECK(false);
        return;
    }
    const fs::path path(file);
    auto recorded = [&](const char* status) {
        std::ifstream input(path);
        std::string contents(std::istreambuf_iterator<char>(input), {});
        return contents.find(std::string("\"status\": \"") + status + "\"") != std::string::npos;
    };
    // The test executable exits immediately, without touching a real installation.
    // Even an exit code of zero cannot confirm success if the old host never stopped.
    for (int code : {0, 1, 5}) {
        Updater updater;
        updater.Start(nullptr, 0, file);
        CHECK(updater.SetInstalling() && recorded("installing"));
        STARTUPINFOW info = {sizeof(info)};
        PROCESS_INFORMATION pi = {};
        std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --installer-result " + std::to_wstring(code);
        if (!CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &info, &pi)) {
            CHECK(false);
            updater.Stop();
            break;
        }
        CloseHandle(pi.hThread);
        updater.ObserveInstaller(pi.hProcess);
        const auto limit = GetTickCount64() + 5000;
        while (updater.Status() == L"installing" && GetTickCount64() < limit) Sleep(1);
        updater.Stop();
        CHECK(updater.Status() == L"failedInstall" && recorded("failedInstall"));
    }
    {
        Updater updater;
        updater.Start(nullptr, 0, file);
        CHECK(updater.SetInstalling());
        updater.ObserveInstaller(nullptr);
        CHECK(!updater.SetInstalling() && updater.Status() == L"installing");
        updater.Stop();
        CHECK(recorded("installing"));
    }
    {
        Updater updater;
        updater.Start(nullptr, 0, file);
        CHECK(updater.Status() != L"installing");
        CHECK(updater.SetInstalling());
        // A live process is still waiting for the host to quit. Stop must
        // interrupt the wait and leave the restart check intact.
        HANDLE running = OpenProcess(SYNCHRONIZE, FALSE, GetCurrentProcessId());
        CHECK(running);
        updater.ObserveInstaller(running);
        CHECK(!updater.SetInstalling() && updater.Status() == L"installing");
        updater.Stop();
        CHECK(recorded("installing"));
        HANDLE lock = CreateFileW(file, GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(lock != INVALID_HANDLE_VALUE);
        Updater locked;
        locked.Start(nullptr, 0, file);
        CHECK(!locked.SetInstalling() && locked.Status() == L"failedInstall");
        locked.Stop();
        if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
        CHECK(recorded("installing"));
    }
    CHECK(DeleteFileW(file));
}

void TestVersions() {
    PresentStats frames;
    CHECK(frames.Percentile(95) == 0 && frames.LongIntervals(0) == -1);
    int64_t tick = 1;
    frames.Record(tick);
    for (int i = 100; i >= 1; --i) frames.Record(tick += i);
    frames.Sort();
    CHECK(frames.Percentile(95) == 95 && frames.Percentile(99) == 99 && frames.LongIntervals(60) == 10);
    for (int i = 0; i < 4000; ++i) frames.Record(++tick);
    CHECK(frames.intervals.size() == 4096 && frames.overflow == 4);
    CHECK(CompareVersions(L"1.0.0", L"1.0.0") == 0);
    CHECK(CompareVersions(L"v1.0.0", L"1.0.0") == 0);
    CHECK(CompareVersions(L"1.0.1", L"1.0.0") > 0);
    CHECK(CompareVersions(L"1.10.0", L"1.9.9") > 0);
    CHECK(CompareVersions(L"2.0", L"1.99.99") > 0);
    CHECK(CompareVersions(L"1.2.0-beta", L"1.2.0") < 0);
    CHECK(CompareVersions(L"1.2.0", L"1.2.0-rc.1") > 0);
    CHECK(CompareVersions(L"0.9.9", L"1.0.0") < 0);
}

const wchar_t* kRelease = LR"({
  "tag_name": "v1.2.0", "html_url": "https://github.com/IMoggsYou/MacWin/releases/tag/v1.2.0",
  "draft": false, "prerelease": false,
  "body": "### Added\r\n\r\n- Scale\r\n\r\n\r\n---\r\n**Download:** `MacWinSetup-1.2.0.exe`",
  "assets": [
    {"name": "MacWinSetup-1.2.0.exe",
     "browser_download_url": "https://github.com/IMoggsYou/MacWin/releases/download/v1.2.0/MacWinSetup-1.2.0.exe"},
    {"name": "SHA256SUMS.txt",
     "browser_download_url": "https://github.com/IMoggsYou/MacWin/releases/download/v1.2.0/SHA256SUMS.txt"}
  ]
})";

void TestRelease() {
    Release r;
    CHECK(ParseLatestRelease(kRelease, &r));
    CHECK(r.version == L"1.2.0");
    CHECK(r.installerName == L"MacWinSetup-1.2.0.exe");
    CHECK(r.notesUrl == L"https://github.com/IMoggsYou/MacWin/releases/tag/v1.2.0");
    CHECK(r.sumsUrl.find(L"SHA256SUMS.txt") != std::wstring::npos);
    CHECK(r.notes == L"### Added\r\n\r\n- Scale");   // without the download footer

    std::wstring draft = kRelease;
    draft.replace(draft.find(L"\"draft\": false"), 14, L"\"draft\": true ");
    CHECK(!ParseLatestRelease(draft, &r));

    // Assets from anywhere else are never used.
    std::wstring foreign = kRelease;
    size_t at = foreign.find(L"https://github.com/IMoggsYou/MacWin/releases/download/v1.2.0/MacWinSetup");
    foreign.replace(at, 19, L"https://evil.example");
    CHECK(!ParseLatestRelease(foreign, &r));

    // After the rename GitHub links the files under the new name; another repository of
    // the same owner is still refused.
    auto rename = [](std::wstring text, const std::wstring& to) {
        for (size_t p; (p = text.find(L"IMoggsYou/MacWin/releases/download")) != std::wstring::npos;)
            text.replace(p + 10, 6, to);
        return text;
    };
    CHECK(ParseLatestRelease(rename(kRelease, L"Lampwin"), &r));
    CHECK(r.installerUrl == L"https://github.com/IMoggsYou/Lampwin/releases/download/v1.2.0/MacWinSetup-1.2.0.exe");
    CHECK(!ParseLatestRelease(rename(kRelease, L"Other"), &r));
    std::wstring mismatch = kRelease;
    mismatch.replace(mismatch.find(L"v1.2.0"), 6, L"v1.2.1");
    CHECK(!ParseLatestRelease(mismatch, &r));
    mismatch = kRelease;
    mismatch.replace(mismatch.find(L"download/v1.2.0"), 15, L"download/v1.2.4");
    CHECK(!ParseLatestRelease(mismatch, &r));
    mismatch = kRelease;
    mismatch.replace(mismatch.find(L"MacWinSetup-1.2.0.exe\""), 21, L"MacWinSetup-1.2.1.exe");
    CHECK(!ParseLatestRelease(mismatch, &r));
    for (auto file : {L"MacWinSetup-1.2.0.exe", L"SHA256SUMS.txt"}) {
        std::wstring duplicate = kRelease;
        size_t begin = duplicate.find(L"{\"name\": \"" + std::wstring(file));
        CHECK(begin != std::wstring::npos);
        duplicate.insert(begin, duplicate.substr(begin, duplicate.find(L'}', begin) + 1 - begin) + L",");
        CHECK(!ParseLatestRelease(duplicate, &r));
    }

    std::wstring badName = kRelease;
    badName.replace(badName.find(L"\"MacWinSetup-1.2.0.exe\""), 23, L"\"..\\\\MacWinSetup.exe\"");
    CHECK(!ParseLatestRelease(badName, &r));

    CHECK(!ParseLatestRelease(L"{\"message\": \"Not Found\"}", &r));
    CHECK(!ParseLatestRelease(L"not json", &r));
}

void TestSums() {
    std::string sums =
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  MacWinSetup-1.2.0.exe\r\n"
        "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff *Other.zip\n";
    CHECK(FindSha256(sums, L"MacWinSetup-1.2.0.exe") == L"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    CHECK(FindSha256(sums, L"other.zip") == L"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff");
    CHECK(FindSha256(sums, L"Missing.exe").empty());
    CHECK(FindSha256(sums + sums, L"MacWinSetup-1.2.0.exe").empty());
    CHECK(FindSha256("zz  MacWinSetup-1.2.0.exe\n", L"MacWinSetup-1.2.0.exe").empty());
}

void TestHosts() {
    CHECK(IsTrustedDownloadHost(L"github.com"));
    CHECK(IsTrustedDownloadHost(L"api.github.com"));
    CHECK(IsTrustedDownloadHost(L"objects.githubusercontent.com"));
    CHECK(IsTrustedDownloadHost(L"release-assets.githubusercontent.com"));
    CHECK(!IsTrustedDownloadHost(L"githubusercontent.com.evil.com"));
    CHECK(!IsTrustedDownloadHost(L"evilgithub.com"));
    CHECK(!IsTrustedDownloadHost(L"example.com"));
}

// A check never calls an unusable release "up to date" (what 1.3.1 did after the rename).
void TestCheckOutcome() {
    CHECK(MayInstallUpdate(L"2.2.0", L"", true, true));
    CHECK(!MayInstallUpdate(L"2.2.0", L"", true, false));
    CHECK(!MayInstallUpdate(L"2.2.0", L"", false, true));
    CHECK(MayInstallUpdate(L"2.2.0", L"2.2.0", false, false));
    CHECK(!MayInstallUpdate(L"2.2.0", L"2.1.1", true, true));
    CHECK(!MayInstallUpdate(L"", L"", true, true));
    CHECK(RestartUpdateStatus(L"installing", L"2.1.1", L"2.2.0", L"2.1.1", true) == L"failedInstall");
    CHECK(RestartUpdateStatus(L"installing", L"2.1.1", L"2.2.0", L"2.2.0", true) == L"upToDate");
    CHECK(RestartUpdateStatus(L"downloading", L"", L"", L"2.1.1", true) == L"failedInstall");
    CHECK(RestartUpdateStatus(L"failed", L"", L"", L"2.1.1", true) == L"idle");
    CHECK(CheckOutcome(true, 200, true, true, true, L"idle") == L"available");
    CHECK(CheckOutcome(true, 200, true, false, false, L"idle") == L"upToDate");
    CHECK(CheckOutcome(false, 404, false, false, true, L"idle") == L"upToDate");
    CHECK(CheckOutcome(true, 200, false, false, true, L"upToDate") == L"unusable");
    CHECK(CheckOutcome(false, 0, false, false, true, L"upToDate") == L"failed");
    // Scheduled checks that fail keep what was shown.
    CHECK(CheckOutcome(true, 200, false, false, false, L"available") == L"available");
    CHECK(CheckOutcome(false, 0, false, false, false, L"checking") == L"idle");
}

void TestLanguages() {
    using i18n::Resolve;
    CHECK(Resolve(L"auto", {L"pl-PL"}) == L"pl");
    CHECK(Resolve(L"auto", {L"de-DE", L"fr-FR"}) == L"fr");
    CHECK(Resolve(L"auto", {L"de-DE", L"it-IT"}) == L"en");
    CHECK(Resolve(L"auto", {L"zh-TW"}) == L"zh-Hans");
    CHECK(Resolve(L"auto", {L"zh-Hans-CN"}) == L"zh-Hans");
    CHECK(Resolve(L"auto", {L"pt-PT"}) == L"pt-BR");
    CHECK(Resolve(L"auto", {L"ar-SA"}) == L"ar");
    CHECK(Resolve(L"auto", {L"bn-IN"}) == L"bn");
    CHECK(Resolve(L"auto", {L"hi-IN"}) == L"hi");
    CHECK(Resolve(L"auto", {L"ja-JP"}) == L"ja");
    CHECK(Resolve(L"auto", {L"ru-RU"}) == L"ru");
    CHECK(Resolve(L"auto", {L"es-MX"}) == L"es");
    CHECK(Resolve(L"auto", {L"en-GB"}) == L"en");
    CHECK(Resolve(L"auto", {}) == L"en");
    CHECK(Resolve(L"ja", {L"pl-PL"}) == L"ja");
    CHECK(Resolve(L"PT-br", {L"pl-PL"}) == L"pt-BR");
    CHECK(Resolve(L"xx", {L"es-ES"}) == L"es");
    CHECK(Resolve(L"", {L"ru-RU"}) == L"ru");
}

bool Matches(std::vector<std::wstring> entries, const wchar_t* path) {
    std::wstring list;
    for (const std::wstring& e : entries) list += e + L'\0';
    list += L'\0';
    list += L'\0';
    mw::ImageNames names;
    mw::MakeImageNames(path, &names);
    return mw::ListMatches(list.c_str(), names);
}

void TestProgramLists() {
    CHECK(Matches({L"notepad.exe"}, L"C:\\Windows\\notepad.exe"));
    CHECK(Matches({L"notepad"}, L"C:\\Windows\\NOTEPAD.EXE"));
    CHECK(Matches({L"c:\\windows\\notepad.exe"}, L"C:\\Windows\\notepad.exe"));
    CHECK(!Matches({L"note"}, L"C:\\Windows\\notepad.exe"));
    CHECK(Matches({L"\\steamapps\\common\\"}, L"D:\\Steam\\steamapps\\common\\Game\\game.exe"));
    CHECK(!Matches({L"\\steamapps\\common\\"}, L"C:\\Program Files\\Steam\\steam.exe"));
    CHECK(Matches({L"\\epic games\\"}, L"C:\\Program Files\\Epic Games\\Fortnite\\x.exe"));
    // A full path to an exe is an exact entry, not a folder pattern.
    CHECK(!Matches({L"c:\\games\\a.exe"}, L"C:\\Games\\a.exe.backup\\b.exe"));
}

void TestJson() {
    json::Value root;
    CHECK(json::Parse(L"{\"future\": {\"x\": [1, 2.5, \"s\"]}, \"enabled\": true, \"name\": \"a\\\"b\\\\c\\u00e9\"}", &root));
    json::Set(&root, L"enabled", json::Bool(false));
    json::Set(&root, L"language", json::String(L"pl"));
    std::wstring text = json::Serialize(root);
    json::Value again;
    CHECK(json::Parse(text, &again));
    CHECK(again.GetBool(L"enabled", true) == false);
    const json::Value* future = again.Get(L"future");
    CHECK(future && future->type == json::Value::Object && future->Get(L"x") && future->Get(L"x")->items.size() == 3);
    CHECK(again.Get(L"name") && again.Get(L"name")->str == L"a\"b\\c\u00e9");
    CHECK(again.Get(L"language") && again.Get(L"language")->str == L"pl");
    CHECK(again.members.front().first == L"future");   // order kept
}

void TestSettingsFiles() {
    CHECK(ProgramListFits({}));
    CHECK(ProgramListFits({std::wstring(2046, L'ą')}));
    CHECK(!ProgramListFits({std::wstring(2047, L'ą')}));
    CHECK(ProgramListFits({std::wstring(2043, L'a'), L"\U0001F510"}));
    CHECK(!ProgramListFits({std::wstring(2044, L'a'), L"\U0001F510"}));
    CHECK(!ProgramListFits({std::wstring(L"foo\0bar", 7)}));
    HostSettings a;
    HostSettings b;
    b.widgets.items.push_back({});
    b.widgets.items[0].text = L"note";
    SettingsChanges note(a, b);
    CHECK(note.widgets && !note.island && !note.frames && !note.publish && !note.appearance && !note.desktop);
    b = a;
    b.genie.durationMs++;
    CHECK(SettingsChanges(a, b).publish && !SettingsChanges(a, b).frames);
    b.genie.cornerRadius++;
    CHECK(SettingsChanges(a, b).frames);
    b = a;
    b.island.youtube = !b.island.youtube;
    CHECK(SettingsChanges(a, b).widgets && SettingsChanges(a, b).island && !SettingsChanges(a, b).frames);
    b = a;
    b.noInject.clear();
    CHECK(SettingsChanges(a, b).policy && SettingsChanges(a, b).frames);
    namespace fs = std::filesystem;
    wchar_t temp[MAX_PATH], file[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, temp) || !GetTempFileNameW(temp, L"mwt", 0, file)) {
        CHECK(false);
        return;
    }
    const fs::path path(file);
    auto write = [&](const std::string& data) {
        std::ofstream out(path, std::ios::binary);
        out << data;
        CHECK(out.good());
    };
    auto read = [&]() {
        std::ifstream in(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const std::string valid = R"({"settingsVersion":2,"language":"pl","future":{"id":17}})";
    SettingsStore store(file);
    using Choice = SettingsStore::UpdateChoice;
    write("{\"updates\": {\r\n \"autoInstall\"\t:\nfalse}, \"settingsVersion\":1}");
    const auto untouched = read();
    CHECK(store.ReadUpdateChoice() == Choice::Manual && read() == untouched);
    write(R"({"other":{"autoInstall":false},"updates":{"check":true}})");
    CHECK(store.ReadUpdateChoice() == Choice::Automatic);
    write(R"({"updates":{"check":false,"autoInstall":true}})");
    CHECK(store.ReadUpdateChoice() == Choice::Disabled);
    for (const auto* invalid : {R"({"updates":{"autoInstall":"true"}})", R"({"updates":null})",
                                R"({"updates":{"check":42}})", R"({"updates":)"}) {
        write(invalid);
        CHECK(store.ReadUpdateChoice() == Choice::Unknown && read() == invalid);
    }
    // Profiles created by a preview can still contain the retired highlight setting.
    for (const char* profile : {R"({"settingsVersion":2,"genie":{"switchAnimations":true}})",
                                R"({"settingsVersion":2,"genie":{"switchAnimations":false}})"}) {
        write(profile);
        CHECK(store.Load() && store.Get().genie.restore);
        store.Get().genie.restore = false;
        SettingsStore reader(file);
        CHECK(store.Save() && reader.Load() && !reader.Get().genie.restore);
    }
    write(R"({"settingsVersion":2,"appearance":{"dayStart":" 8:5 ","nightStart":"23:59"}})");
    CHECK(store.Load() && store.Get().appearance.dayStartMinutes == 485 &&
          store.Get().appearance.nightStartMinutes == 1439);
    write(R"({"settingsVersion":2,"appearance":{"dayStart":"8:10x","nightStart":"24:00"}})");
    CHECK(store.Load() && store.Get().appearance.dayStartMinutes == 420 &&
          store.Get().appearance.nightStartMinutes == 1140);
    for (size_t n : {1048575u, 1048576u}) {
        std::string large = valid;
        large.resize(n, ' ');
        write(large);
        CHECK(store.Load() && store.Get().language == L"pl");
        CHECK(read() == large);
    }
    std::vector<std::string> bad = {"", "[]", "{", R"({"x":1,"x":2})", R"({"x":"\uD800"})",
        R"({"x":"\u0x10"})", R"({"n":1e9999})", R"({"n":+1})", R"({"n":01})", R"({"n":2.})",
        "{\"x\":\"\xff\"}", "{\"x\":\"\n\"}", valid + std::string(1048577 - valid.size(), ' ')};
    for (const auto& data : bad) {
        write(data);
        CHECK(!store.Load() && !store.Save() && store.Get().language == L"pl");
        SettingsStore first(file);
        CHECK(!first.Load() && !first.Save());
        CHECK(read() == data);
    }
    write(valid);
    CHECK(store.Load());
    std::string tooLong = R"({"settingsVersion":2,"noInject":[")" + std::string(2047, 'b') + R"("]})";
    write(tooLong);
    CHECK(!store.Load() && store.Get().language == L"pl" && read() == tooLong);
    write(R"({"settingsVersion":2,"noInject":[]})");
    CHECK(store.Load() && store.Get().noInject.empty());
    write(R"({"settingsVersion":1,"noInject":["custom.exe"]})");
    CHECK(store.Load() && store.Get().noInject.size() == DefaultNoInject().size() + 1);
    std::string migrated = read();
    CHECK(store.Load() && read() == migrated && store.Get().noInject[0] == L"custom.exe");
    write(valid);
    CHECK(store.Load());
    HANDLE lock = CreateFileW(file, GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(lock != INVALID_HANDLE_VALUE);
    CHECK(store.ReadUpdateChoice() == Choice::Unknown);
    CHECK(!store.Save() && !store.Load() && !store.Save());
    CloseHandle(lock);
    CHECK(read() == valid && store.Load());
    store.Get().language.assign(1048577, L'x');
    CHECK(!store.Save() && read() == valid);
    CHECK(store.Load());
    write("{");
    CHECK(!store.Save() && read() == "{");
    fs::remove(path);
    CHECK(!store.Load() && !fs::exists(path));
    SettingsStore fresh(file);
    CHECK(fresh.Load() && read().find("\"welcome\": true") != std::string::npos);
    CHECK(fresh.Save() && fresh.Load());
    write(R"({"settingsVersion":2,"enabled":true,"widgets":{"grid":"halves","items":[)"
          R"({"type":"notes","id":"n","text":"old","row":4,"col":0,"custom":99}]}})");
    SettingsStore tray(file), desktop(file), notes(file);
    CHECK(tray.Load() && desktop.Load() && notes.Load());
    if (!desktop.Get().widgets.items.empty() && !notes.Get().widgets.items.empty()) {
        tray.Get().enabled = false;
        desktop.Get().widgets.items[0].row = 8;
        notes.Get().widgets.items[0].text = L"new";
        CHECK(notes.Save() && tray.Save() && desktop.Save());
        CHECK(!desktop.Get().enabled && desktop.Get().widgets.items[0].row == 8);
        CHECK(desktop.Get().widgets.items[0].text == L"new" && read().find("\"custom\": 99") != std::string::npos);
        tray.Get().widgets.items[0].row = 9;
        CHECK(!tray.Save());
        CHECK(tray.Load() && tray.Get().widgets.items[0].row == 8);
        desktop.Get().widgets.items.clear();
        CHECK(desktop.Save());
        tray.Get().widgets.items[0].text = L"late edit";
        CHECK(!tray.Save() && tray.Load() && tray.Get().widgets.items.empty());
    } else CHECK(false);
    std::wstring lockPath = path.wstring() + L".lock";
    lock = CreateFileW(lockPath.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(lock != INVALID_HANDLE_VALUE);
    tray.Get().enabled = true;
    CHECK(!tray.Save() && !tray.Get().enabled);
    CloseHandle(lock);
    CHECK(tray.Save());
    fs::remove(path);
    fs::remove(lockPath);
}

void TestPendingLookup() {
    PendingLookup<int> pending;
    HWND h = (HWND)3;
    int a = 1, b = 2;
    std::vector<int> completed;
    auto done = [&](int* job, DockTarget dock) { completed.push_back(*job + dock.x); };
    auto first = pending.Begin(h, &a, DockTarget{10, 0, 0, false});
    CHECK(first && !pending.Begin(h, &b, {}));
    CHECK(pending.Take(h, 0, done));
    auto second = pending.Begin(h, &b, DockTarget{20, 0, 0, false});
    CHECK(!pending.Take(h, first, done));
    CHECK(pending.Take(h, second, done));
    CHECK(!pending.Take(h, second, done));
    CHECK(completed.size() == 2 && completed[0] == 11 && completed[1] == 22);
    for (int i = 0; i < 100; ++i) {
        auto ticket = pending.Begin(h, &a, {});
        std::thread locator([&] { pending.Take(h, ticket, done); });
        pending.Take(h, 0, done);
        locator.join();
    }
    CHECK(completed.size() == 102);
}

void TestNotes() {
    widgets::MediaCommands commands;
    widgets::MediaInfo song;
    using Button = widgets::MediaCommand;
    Button got = Button::PlayPause;
    CHECK(!commands.Push(Button::Next, song));
    song.present = true;
    song.source = L"player";
    song.session = 4;
    CHECK(commands.Push(Button::Next, song) && commands.Push(Button::Next, song));
    CHECK(commands.Push(Button::Previous, song));
    CHECK(commands.Pop(song, &got) && got == Button::Next);
    CHECK(commands.Pop(song, &got) && got == Button::Next);
    CHECK(commands.Pop(song, &got) && got == Button::Previous);
    CHECK(!commands.Pop(song, &got));
    CHECK(commands.Push(Button::PlayPause, song));
    ++song.session;
    CHECK(!commands.Pop(song, &got));
    CHECK(commands.Push(Button::Previous, song));
    song.source = L"replacement";
    CHECK(!commands.Pop(song, &got));
    widgets::CoverRetry retry;
    CHECK(retry.Needed(false, false, 1));
    CHECK(!retry.Needed(true, false, 2000));
    CHECK(retry.Needed(true, false, 2001));
    CHECK(!retry.Needed(true, true, 6002));
    CHECK(retry.Needed(false, true, 6003));
    song.present = true;
    auto otherAlbum = song;
    CHECK(song.SameTrack(otherAlbum));
    otherAlbum.album = L"Live";
    CHECK(!song.SameTrack(otherAlbum));
    DISPLAYCONFIG_PATH_INFO paths[3] = {};
    paths[2].sourceInfo.id = 1;
    CHECK(island::Duplicated(paths, 0) && !island::Duplicated(paths, 2));
    paths[1].sourceInfo.adapterId.HighPart = 1;
    CHECK(!island::Duplicated(paths, 0));
    using island::View;
    island::Notes notes;
    notes.Push(View::Output, 3200, 0);
    CHECK(notes.Next(0, false) == View::Output);
    notes.Push(View::Silent, 2600, 10);
    notes.Push(View::Sound, 2600, 15);
    notes.Push(View::LowBattery, 4000, 20);
    CHECK(notes.Next(20, true) == View::LowBattery);
    CHECK(notes.Next(4021, false) == View::Sound);
    CHECK(notes.Next(6000, false) == View::None);
    notes.Push(View::AirplaneOn, 1000, 7000);
    CHECK(notes.Next(7000, false) == View::AirplaneOn);
    notes.Push(View::AirplaneOff, 1500, 7010);
    CHECK(notes.Next(9000, true) == View::AirplaneOff);
    notes.Filter([](View v) { return v == View::Output; });
    CHECK(notes.Next(9001, true) == View::None);
}

void TestActivation() {
    ActivationTracker model;
    HWND a = (HWND)1, b = (HWND)2, c = (HWND)3;
    model.Visible(a, 1, 11, true);
    model.Visible(b, 2, 22, true);
    CHECK(model.Focus(a, 1, 11, 0) && !model.Consume().target.hwnd);
    for (DWORD i = 0; i < 100; ++i) {
        HWND target = i % 2 ? a : b;
        DWORD pid = i % 2 ? 1 : 2;
        CHECK(model.Focus(target, pid, pid * 11, i));
        CHECK(!model.Focus(target, pid, pid * 11, i));
        Activation change = model.Consume();
        CHECK(change.target.hwnd == target && change.source.hwnd != target && change.eventTime == i);
        CHECK(!model.Consume().target.hwnd);
    }
    model.Focus(b, 2, 22, 100);
    model.Focus(c, 3, 33, 101);
    CHECK(!model.Consume().target.hwnd);  // first show overrides the old request
    model.Focus(a, 1, 11, 102);
    model.Focus(b, 2, 22, 103);
    auto latest = model.Consume();
    CHECK(latest.target.hwnd == b && latest.source.hwnd == a);
    model.Focus(a, 1, 11, 104);
    model.Forget(a);
    CHECK(!model.Consume().target.hwnd);
    model.Focus(b, 2, 22, 105);
    model.Forget(b);
    model.Focus(b, 2, 22, 106);
    CHECK(!model.Consume().target.hwnd);
    model.Focus(c, 3, 33, 107);
    model.Focus(b, 2, 22, 108);
    CHECK(model.Consume().target.generation != latest.target.generation);
    model.Focus(c, 3, 34, 109);
    CHECK(!model.Consume().target.hwnd);
    model.Reset();
    CHECK(model.Focus(a, 1, 11, 110) && !model.Consume().target.hwnd);
    // A desktop reorder can arrive first or be the only indication of the
    // foreground change. It must not turn a first show into a second effect.
    model.Visible(b, 2, 22, true);
    CHECK(!model.CanReconcile(a, 1, 11));
    CHECK(!model.CanReconcile(b, 2, 23) && !model.CanReconcile(b, 3, 22));
    CHECK(!model.CanReconcile(c, 3, 33));
    model.Visible(c, 3, 33);
    CHECK(!model.CanReconcile(c, 3, 33));
    for (DWORD i = 0; i < 100; ++i) {
        HWND target = i % 2 ? a : b;
        DWORD pid = i % 2 ? 1 : 2;
        // Include a missing primary event, duplicates, and both arrival orders.
        bool primaryFirst = i % 3 == 1;
        if (primaryFirst) CHECK(model.Focus(target, pid, pid * 11, i));
        bool repair = model.CanReconcile(target, pid, pid * 11);
        CHECK(repair != primaryFirst);
        if (repair) CHECK(model.Focus(target, pid, pid * 11, i));
        if (i % 3 == 2) CHECK(!model.Focus(target, pid, pid * 11, i));
        CHECK(!model.CanReconcile(target, pid, pid * 11));
        auto change = model.Consume();
        CHECK(change.target.hwnd == target && change.source.hwnd == (target == a ? b : a));
        CHECK(model.Consume().sequence == 0);
    }
    model.Forget(b);
    CHECK(!model.CanReconcile(b, 2, 22));
    model.Visible(b, 2, 22);
    CHECK(!model.CanReconcile(b, 2, 22));
}

void TestChannelHandoff() {
    using namespace channel;
    CHECK(Decide(false, false, false) == Start::Launch);
    CHECK(Decide(false, false, true) == Start::Launch);
    CHECK(Decide(true, false, false) == Start::Reuse);
    CHECK(Decide(true, false, true) == Start::Ignore);
    CHECK(Decide(false, true, true) == Start::Ignore);
    CHECK(Decide(false, true, false) == Start::Switch);
    CHECK(wcscmp(MACWIN_PEER_CLASS, MACWIN_HOST_WNDCLASS) != 0);
    CHECK(wcscmp(MACWIN_PEER_QUIT, MACWIN_QUIT_MESSAGE) != 0);
    CHECK((wcscmp(MACWIN_DESKTOP_OWNER, MACWIN_SINGLE_INSTANCE) != 0) == development);

    // Private names, never the running desktop's mutexes or host windows.
    const auto key = L"Local\\Lampwin_Test_" + std::to_wstring(GetCurrentProcessId());
    const auto dev = key + L"_Dev";
    for (int i = 0; i < 100; ++i) {
        DesktopOwner owner, rival;
        CHECK(owner.Take(key.c_str(), i % 2 ? dev.c_str() : nullptr));
        CHECK(!rival.Take(key.c_str(), i % 2 ? nullptr : dev.c_str()));
    }
    DesktopOwner busy, collision, recovered;
    CHECK(busy.Take(dev.c_str(), nullptr));
    CHECK(!collision.Take(key.c_str(), dev.c_str()));
    CHECK(recovered.Take(key.c_str(), nullptr));

    // A message-only window has no pixels, focus or taskbar button.
    HWND endpoint = CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    CHECK(endpoint && done);
    if (endpoint && done) {
        const DWORD pid = GetCurrentProcessId();
        const UINT quit = WM_APP + 18;
        MSG msg = {};
        CHECK(RequestStop(endpoint, pid + 1, quit, done, false, 0) == 1);
        CHECK(!PeekMessageW(&msg, endpoint, quit, quit, PM_REMOVE));
        CHECK(RequestStop(endpoint, pid, quit, done, false, 0) == 2);
        CHECK(PeekMessageW(&msg, endpoint, quit, quit, PM_REMOVE));
        SetEvent(done);
        CHECK(RequestStop(endpoint, pid, quit, done, false, 0) == 0);
        CHECK(PeekMessageW(&msg, endpoint, quit, quit, PM_REMOVE));
    }
    if (done) CloseHandle(done);
    if (endpoint) DestroyWindow(endpoint);
}

void TestMaintenance() {
    using namespace maintenance;
    CHECK(!SameProfile(L"", L"") && !SameProfile(L"admin", L""));
    CHECK(!SameProfile(L"admin", L"desktop") && SameProfile(L"desktop", L"desktop"));
    const wchar_t* root = L"C:\\Program Files\\MacWin";
    CHECK(MatchesImage(root, L"C:\\Program Files\\MacWin\\MACWIN.EXE", L"MacWin.exe"));
    CHECK(MatchesImage(L"C:\\MacWin\\", L"C:\\MacWin\\MacWin.Settings.exe", L"macwin.settings.exe"));
    CHECK(!MatchesImage(root, L"C:\\Program Files\\MacWinDev\\MacWin.exe", L"MacWin.exe"));
    CHECK(!MatchesImage(root, L"C:\\Development\\MacWin.exe", L"MacWin.exe"));
    CHECK(!MatchesImage(root, L"C:\\Program Files\\MacWin\\Other.exe", L"MacWin.exe"));
    CHECK(!MatchesImage(L"", L"MacWin.exe", L"MacWin.exe"));
}

void TestWindowWorker() {
    // Hidden test windows only. Every failed Create must allow another Apply,
    // including Stop before Ready and reactivation during cleanup.
    constexpr UINT notice = WM_APP + 31, update = WM_APP + 32;
    HWND owner = CreateWindowW(L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    CHECK(owner);
    if (!owner) return;
    WindowWorker<int> worker;
    worker.Init(owner, notice, update, [](HWND owner, UINT msg, std::unique_ptr<int> first) {
        if (*first < 0) return;   // simulate a failed control window creation
        HWND target = CreateWindowW(L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
        if (!target) return;
        if (PostMessageW(owner, msg, kWorkerReady, (LPARAM)target)) {
            MSG m;
            while (GetMessageW(&m, target, 0, 0) > 0) {
                if (m.message == kWorkerStop) break;
                if (m.message == update) {
                    std::unique_ptr<int> next((int*)m.lParam);
                    PostMessageW(owner, msg, 3, *next);
                }
            }
        }
        DestroyWindow(target);
    });
    auto receive = [&](WPARAM expected, LPARAM value = 0) {
        ULONGLONG deadline = GetTickCount64() + 3000;
        while (GetTickCount64() < deadline) {
            MSG m;
            if (PeekMessageW(&m, owner, notice, notice, PM_REMOVE)) {
                worker.OnMessage(m.wParam, m.lParam);
                return m.wParam == expected && (expected != 3 || m.lParam == value);
            }
            if (MsgWaitForMultipleObjectsEx(0, nullptr, 100, QS_POSTMESSAGE, MWMO_INPUTAVAILABLE) == WAIT_FAILED)
                return false;
        }
        return false;
    };
    for (int i = 0; i < 100; ++i) {
        worker.Apply(-1);
        if (!receive(kWorkerDone) || worker.Busy()) { CHECK(false); break; }
        worker.Apply(1);
        worker.Stop();
        if (!receive(kWorkerReady)) { CHECK(false); break; }
        worker.Apply(2);
        if (!receive(kWorkerDone) || !worker.Busy()) { CHECK(false); break; }
        worker.Apply(3);
        worker.Apply(4);
        if (!receive(kWorkerReady) || !receive(3, 4)) { CHECK(false); break; }
        worker.Stop();
        if (!receive(kWorkerDone) || worker.Busy()) { CHECK(false); break; }
    }
    CHECK(!worker.Busy());
    DestroyWindow(owner);
}

void TestWidgetGrid() {
    using namespace widgets;
    // 1920 x 1040 work area at 100 %: cells of 164 px, 16 px apart, 24 px from the edges
    // (12 from the taskbar), rows and columns half a cell.
    Grid grid({0, 0, 1920, 1040}, 1.0);
    CHECK(grid.Cols() == 20);
    CHECK(grid.Rows() == 11);
    CHECK(grid.CardSize(SpanOf(Size::Small)).cx == 164);
    CHECK(grid.CardSize(SpanOf(Size::Medium)).cx == 344);
    CHECK(grid.CardSize(SpanOf(Size::Large)).cy == 344);
    // Column 0 is the rightmost; a wider widget grows to the left.
    RECT r = grid.Rect({0, 0, SpanOf(Size::Small)});
    CHECK(r.right == 1920 - 24 && r.top == 24 && r.left == 1920 - 24 - 164);
    RECT m = grid.Rect({0, 2, SpanOf(Size::Medium)});
    CHECK(m.right == 1920 - 24 && m.left == 1920 - 24 - 344 && m.top == 24 + 180);
    CHECK(grid.Rect({0, 1, SpanOf(Size::Small)}).top == 24 + 90);
    CHECK(grid.Rect({1, 0, SpanOf(Size::Small)}).right == 1920 - 24 - 90);
    CHECK(!grid.Inside({17, 0, SpanOf(Size::Medium)}));
    CHECK(grid.Inside({16, 7, SpanOf(Size::Large)}));
    CHECK(!grid.Inside({16, 8, SpanOf(Size::Large)}));
    // The last column lies on the left margin, clear of the one next to it.
    RECT leftmost = grid.Rect({18, 0, SpanOf(Size::Small)});
    CHECK(leftmost.left == 24 && leftmost.right + 16 <= grid.Rect({16, 0, SpanOf(Size::Small)}).left);
    CHECK(grid.Rect({16, 0, SpanOf(Size::Medium)}).left == 24);
    // The last row lies on the bottom margin, right above the taskbar, clear of the one
    // above it.
    RECT low = grid.Rect({0, 9, SpanOf(Size::Small)});
    CHECK(low.bottom == 1040 - 12 && low.top >= grid.Rect({0, 7, SpanOf(Size::Small)}).bottom + 16);
    CHECK(grid.Rect({0, 7, SpanOf(Size::Large)}).bottom == 1040 - 12);

    // New widgets fill the top row from the right.
    std::vector<Slot> taken;
    Slot s;
    CHECK(grid.First(SpanOf(Size::Medium), taken, &s) && s.col == 0 && s.row == 0);
    taken.push_back(s);
    CHECK(grid.First(SpanOf(Size::Small), taken, &s) && s.col == 4 && s.row == 0);
    taken.push_back(s);
    CHECK(Overlaps({1, 0, SpanOf(Size::Large)}, taken[0]));
    CHECK(Overlaps({3, 0, SpanOf(Size::Small)}, taken[1]));
    CHECK(!Overlaps({6, 0, SpanOf(Size::Small)}, taken[1]));
    // Dropped near a taken slot: the closest free one.
    RECT first = grid.Rect({0, 0, SpanOf(Size::Small)});
    CHECK(grid.Nearest(SpanOf(Size::Small), {first.left + 30, first.top + 20}, taken, &s));
    CHECK(s.row == 2 && s.col == 0);

    // Nothing fits on a tiny screen.
    Grid tiny({0, 0, 200, 150}, 1.0);
    CHECK(!tiny.First(SpanOf(Size::Small), {}, &s));
    // Any screen: a large widget always fits; a roomy one keeps its size.
    CHECK(FitUnit({0, 0, 1920, 1040}, 1.0) == 1.0);
    double fit = FitUnit({0, 0, 800, 560}, 1.5);
    CHECK(fit < 1.5 && fit > 1.4);
    CHECK(Grid({0, 0, 800, 560}, fit).First(SpanOf(Size::Large), {}, &s));
    CHECK(Grid({0, 0, 1080, 1872}, FitUnit({0, 0, 1080, 1872}, 2.0)).First(SpanOf(Size::Large), {}, &s));
    // 150 %: whole pixels.
    Grid big({0, 0, 2560, 1400}, 1.5);
    CHECK(big.CellPx() == 246 && big.CardSize(SpanOf(Size::Medium)).cx == 246 * 2 + 24);
}

void TestWidgetNames() {
    using namespace widgets;
    Kind k;
    CHECK(KindFromName(L"weather", &k) && k == Kind::Weather);
    CHECK(!KindFromName(L"stocks", &k));
    for (int i = 0; i < (int)Kind::Count; ++i) CHECK(KindFromName(KindName((Kind)i), &k) && k == (Kind)i);
    CHECK(SizeFromName(L"large") == Size::Large && SizeFromName(L"huge") == Size::Small);
    CHECK(LookFromName(L"dark") == Look::Dark && LookFromName(L"") == Look::Auto);
    CHECK(!Supports(Kind::Clock, Size::Large) && Supports(Kind::Calendar, Size::Large));
    CHECK(!Supports(Kind::Countdown, Size::Large) && Supports(Kind::NowPlaying, Size::Medium));
}

void TestCountdown() {
    using namespace widgets;
    SYSTEMTIME day = {}, today = {};
    CHECK(ParseDay(L"2026-12-24", &day) && day.wYear == 2026 && day.wMonth == 12 && day.wDay == 24);
    CHECK(day.wDayOfWeek == 4);   // a Thursday
    CHECK(!ParseDay(L"2026-02-30", &day) && !ParseDay(L"2026-13-01", &day) && !ParseDay(L"", &day));
    CHECK(!ParseDay(L"24.12.2026", &day) && !ParseDay(L"2026-1-024", &day) && !ParseDay(L"2026-12-24x", &day));
    CHECK(ParseDay(L"2026-10-27", &today));
    today.wHour = 23;   // the time of day doesn't count
    today.wMinute = 59;
    CHECK(ParseDay(L"2026-10-28", &day) && DaysBetween(today, day) == 1);
    CHECK(ParseDay(L"2026-10-26", &day) && DaysBetween(today, day) == -1);
    CHECK(ParseDay(L"2027-10-27", &day) && DaysBetween(today, day) == 365);
    CHECK(DaysBetween(today, today) == 0);
}

void TestMediaAppName() {
    using namespace widgets;
    CHECK(MediaAppName(L"Spotify.exe") == L"Spotify");
    CHECK(MediaAppName(L"SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify") == L"Spotify");
    CHECK(MediaAppName(L"MSEdge") == L"Microsoft Edge");
    CHECK(MediaAppName(L"Chrome") == L"Google Chrome");
    CHECK(MediaAppName(L"308046B0AF4A39CB") == L"Firefox");
    CHECK(MediaAppName(L"Microsoft.ZuneMusic_8wekyb3d8bbwe!Microsoft.ZuneMusic") == L"Media Player");
    CHECK(MediaAppName(L"foobar2000.exe") == L"Foobar2000");
    CHECK(MediaAppName(L"6E7F1A2B3C4D5E6F") == L"");
    CHECK(MediaAppName(L"") == L"");
}

const wchar_t* kForecast = LR"({
  "latitude": 50.3, "longitude": 18.9,
  "current": {"time": "2026-10-23T14:15", "interval": 900, "temperature_2m": 21.6, "weather_code": 1, "is_day": 1},
  "hourly": {
    "time": ["2026-10-23T12:00", "2026-10-23T13:00", "2026-10-23T14:00", "2026-10-23T15:00", "2026-10-23T16:00"],
    "temperature_2m": [19.0, 20.5, 21.0, 22.4, null],
    "weather_code": [3, 2, 1, 61, 0],
    "is_day": [1, 1, 1, 1, 0]
  },
  "daily": {
    "time": ["2026-10-23", "2026-10-24", "2026-10-25"],
    "weather_code": [1, 63, 95],
    "temperature_2m_max": [24.8, 17.0, 15.2],
    "temperature_2m_min": [12.1, 10.0, -0.4]
  }
})";

void TestForecast() {
    using namespace widgets;
    Forecast f;
    CHECK(ParseForecast(kForecast, &f));
    CHECK(f.valid && f.temp > 21.5 && f.temp < 21.7 && !f.night);
    CHECK(f.cond.sky == Sky::MostlySunny && f.cond.icon == Icon::Sun);
    CHECK(f.low > 12 && f.low < 12.2 && f.high > 24.7 && f.high < 24.9);
    // Now (14:xx, the current values), then 15:00; 16:00 has no temperature.
    CHECK(f.hours.size() == 2);
    CHECK(f.hours.size() == 2 && f.hours[0].hour == 14 && f.hours[1].hour == 15 &&
          f.hours[1].cond.sky == Sky::Rain);
    CHECK(f.days.size() == 3 && f.days[0].date.wDayOfWeek == 5 && f.days[2].date.wDay == 25);
    CHECK(f.days.size() == 3 && f.days[2].cond.icon == Icon::Storm && f.days[2].low < 0);
    CHECK(!ParseForecast(L"{\"error\": true, \"reason\": \"x\"}", &f));
    CHECK(!ParseForecast(L"not json", &f));

    CHECK(FromWmo(0, false).sky == Sky::Clear && FromWmo(0, false).icon == Icon::Moon);
    CHECK(FromWmo(2, true).icon == Icon::SunCloud && FromWmo(45, true).icon == Icon::Fog);
    CHECK(FromWmo(77, true).sky == Sky::Snow && FromWmo(57, true).icon == Icon::Sleet);
    CHECK(FromWmo(1234, true).sky == Sky::Cloudy);
    std::wstring url = ForecastUrl(50.2945, 18.9178, true);
    CHECK(url.find(L"https://api.open-meteo.com/v1/forecast?latitude=50.2945&longitude=18.9178") == 0);
    CHECK(url.find(L"temperature_unit=fahrenheit") != std::wstring::npos);
}

void TestLocation() {
    using namespace widgets;
    // Rounded to about a kilometre before anything leaves the PC.
    CHECK(RoundCoordinate(50.29634) == 50.3 && RoundCoordinate(-18.91777) == -18.92);
    CHECK(DistanceKm(50.30, 18.92, 50.30, 18.92) < 0.001);
    double km = DistanceKm(52.2297, 21.0122, 50.0647, 19.9450);   // Warsaw - Krakow
    CHECK(km > 250 && km < 254);
    std::wstring url = PlaceNameUrl(50.2963, 18.9177, L"pl-PL\"&x");
    CHECK(url == L"https://nominatim.openstreetmap.org/reverse?format=jsonv2&zoom=12&lat=50.30&lon=18.92"
                 L"&accept-language=pl-PLx");
    std::wstring name;
    CHECK(ParsePlaceName(LR"({"name": "x", "address": {"town": "Bytom", "county": "Silesia"}})", &name) &&
          name == L"Bytom");
    CHECK(ParsePlaceName(LR"({"address": {"city": "Kraków", "town": "y"}})", &name) && name == L"Kraków");
    CHECK(ParsePlaceName(LR"({"name": "Sea", "address": {}})", &name) && name == L"Sea");
    CHECK(!ParsePlaceName(LR"({"error": "Unable to geocode"})", &name));
    CHECK(!ParsePlaceName(L"<html>", &name));
}

// The genie's time curves must stay symmetric (a running genie turns around without a
// jump), and every style must start on the window and end faded out.
void TestCaptureAlpha() {
    const RECT crop = {1, 0, 101, 1};
    DWORD pixels[102] = {};
    pixels[0] = pixels[101] = 0xffffffff;
    CHECK(!mw::MissingGdiAlpha(pixels, 102, crop, false));
    for (int zeros : {49, 50, 51, 90, 99}) {
        for (int x = 1; x <= 100; ++x) pixels[x] = x <= zeros ? 0 : 0x80402010;
        CHECK(!mw::MissingGdiAlpha(pixels, 102, crop, false));
        CHECK(!mw::MissingGdiAlpha(pixels, 102, crop, true));
    }
    for (int x = 1; x <= 100; ++x) pixels[x] = 0x00aabbcc;
    CHECK(mw::MissingGdiAlpha(pixels, 102, crop, false));
    CHECK(!mw::MissingGdiAlpha(pixels, 102, crop, true));
    pixels[99] = 0x01000000;
    CHECK(!mw::MissingGdiAlpha(pixels, 102, crop, false));
}

void TestGenieCurves() {
    DeviceRetry retry;
    ULONGLONG now = 0xffffffffu;
    CHECK(retry.Timeout(now) == INFINITE);
    retry.Lost(now);
    for (int attempt = 0; attempt < 20; ++attempt) {
        CHECK(retry.Timeout(now) == 0);
        retry.Failed(now);
        DWORD wait = retry.Timeout(now);
        CHECK(wait >= 250 && wait <= 30000 && (attempt < 7 || wait == 30000));
        now += wait;
        CHECK(retry.Timeout(now - 1) == 1);
    }
    retry.Ready();
    CHECK(!retry.Pending() && retry.Timeout(now) == INFINITE);
    retry.Lost(now);
    retry.Failed(now);
    CHECK(retry.Timeout(now) == 250);
    for (int style : {kGenieModern, kGenieClassic, kGenieScale}) {
        GenieParams g = {};
        g.style = style;
        for (int i = 0; i <= 20; ++i) {
            float x = i / 20.0f;
            CHECK(fabsf(GenieEase(g, 1.0f - x) - (1.0f - GenieEase(g, x))) < 1e-5f);
        }
    }
    for (int style : {kGenieModern, kGenieClassic, kGenieScale, kGenieShatter, kGenieFragments, kGenieZoom}) {
        for (bool closing : {false, true}) {
            GenieParams g = {};
            g.style = style;
            g.closing = closing;
            CHECK(GenieEase(g, 0.0f) == 0.0f && GenieEase(g, 1.0f) == 1.0f);
            CHECK(GenieFade(g, 0.0f) == 1.0f && GenieFade(g, 1.0f) == 0.0f);
            if (!closing) {
                for (int i = 0; i <= 1000; ++i) {
                    float raw = i / 1000.0f;
                    CHECK(fabsf(GenieProgress(g, true, raw) - GenieProgress(g, false, 1 - raw)) < 1e-5f);
                }
            }
        }
    }
    // Pieces flying together slow down as they settle: the opening curve ends flat.
    GenieParams open = {};
    open.style = kGenieFragments;
    CHECK(GenieEase(open, 1.0f) - GenieEase(open, 0.99f) < 0.001f);

    // Zoom opening: a gentle overshoot (t dips below 0, the window grows past its size by
    // about kZoomOvershoot), never a wild one; fully shown while it does.
    GenieParams zoom = {};
    zoom.style = kGenieZoom;
    float peak = 0.0f;
    for (int i = 0; i <= 200; ++i) peak = fmaxf(peak, GenieEase(zoom, i / 200.0f));
    CHECK(peak > 1.005f && peak < 1.03f);
    CHECK(GenieFade(zoom, 1.0f - peak) == 1.0f);
    zoom.closing = true;
    CHECK(fabsf(GenieEase(zoom, 0.5f) - 0.5f) < 1e-5f);   // closing: the smooth symmetric curve
    GenieParams g = {};
    g.style = kGenieScale;
    g.win = {100, 200, 800, 600};
    g.icon = {1000, 1400, 32, 24};
    float x, y;
    GenieVertex(g, 0.0f, 0.0f, 0.0f, &x, &y);
    CHECK(fabsf(x - 100) < 0.01f && fabsf(y - 200) < 0.01f);
    GenieVertex(g, 1.0f, 1.0f, 0.0f, &x, &y);
    CHECK(fabsf(x - 900) < 0.01f && fabsf(y - 800) < 0.01f);
    GenieVertex(g, 0.0f, 0.0f, 1.0f, &x, &y);
    CHECK(fabsf(x - 1000) < 0.01f && fabsf(y - 1400) < 0.01f);
    GenieVertex(g, 1.0f, 1.0f, 1.0f, &x, &y);
    CHECK(fabsf(x - 1032) < 0.01f && fabsf(y - 1424) < 0.01f);
    CHECK(!GenieFrameDegenerate(g, 0.5f));

    // Shatter: 9 cells along the longer side, fragments 5; never fewer than 3 along either.
    int cols = 0, rows = 0;
    ShatterGrid(1200, 800, kShatterCells, &cols, &rows);
    CHECK(cols == 9 && rows == 6);
    ShatterGrid(500, 1000, kShatterCells, &cols, &rows);
    CHECK(cols == 5 && rows == 9);
    ShatterGrid(100, 2000, kShatterCells, &cols, &rows);
    CHECK(cols == 3 && rows == 9);
    ShatterGrid(1200, 800, kFragmentCells, &cols, &rows);
    CHECK(cols == 5 && rows == 3);
    for (int style : {kGenieShatter, kGenieFragments}) {
        g.style = style;
        CHECK(!GenieFrameDegenerate(g, 0.5f) && GenieFrameDegenerate(g, 1.0f));
    }
}

// Sunrise and sunset against published times (minutes after 00:00 UTC, within 3 minutes).
void TestCornerBands() {
    for (bool known : {false, true}) {
        for (int backdrop : {DWMSBT_MAINWINDOW, DWMSBT_TRANSIENTWINDOW, DWMSBT_TABBEDWINDOW})
            CHECK(!mw::CanShapeFrame(known, true, false, false, false, backdrop));
        CHECK(!mw::CanShapeFrame(known, true, false, true, true, DWMSBT_AUTO));
        CHECK(mw::CanShapeFrame(known, true, false, false, true, DWMSBT_NONE));
    }
    CHECK(!mw::CanShapeFrame(false, true, true, false, false, DWMSBT_NONE));
    CHECK(!mw::CanShapeFrame(false, false, false, false, false, DWMSBT_NONE));
    CHECK(!mw::CanShapeFrame(false, true, false, false, false, DWMSBT_AUTO));
    CHECK(mw::CanShapeFrame(true, true, false, false, true, DWMSBT_AUTO));
    for (int angle = 0; angle <= 90; ++angle) {
        const float x = cosf(angle * 0.017453293f), y = sinf(angle * 0.017453293f);
        float previous = 1;
        for (int i = -100; i <= 100; ++i) {
            const float distance = i * 0.01f;
            const float coverage = mw::EdgeCoverage(distance, x, y);
            CHECK(coverage >= 0 && coverage <= previous);
            CHECK(fabsf(coverage + mw::EdgeCoverage(-distance, y, x) - 1) < 1e-5f);
            previous = coverage;
        }
    }
    CHECK(mw::NativeCorner(0) == DWMWCP_DONOTROUND && mw::NativeCorner(4) == DWMWCP_ROUNDSMALL);
    CHECK(mw::NativeCorner(8) == DWMWCP_ROUND && mw::NativeCorner(40) == DWMWCP_ROUND);

    for (int dpi : {96, 120, 144, 168, 192, 288}) {
        for (int radius : {0, 1, 4, 8, 15, 25, 40}) {
            for (int smooth : {0, 25, 50, 75, 100}) {
                for (const RECT& rect : {RECT{4, 5, 44, 45}, RECT{-37, -71, 66, -4}, RECT{10, 0, 801, 1024},
                                         RECT{0, 9, 2560, 1449}, RECT{7, 11, 408, 8203}}) {
                    const int w = rect.right - rect.left, h = rect.bottom - rect.top;
                    const mw::CornerBands shape(w, h, MulDiv(radius, dpi, 96), smooth);
                    std::vector<RECT> bands(shape.Capacity());
                    int count = shape.Write(rect, bands.data());
                    CHECK(count > 0 && count <= shape.Capacity());
                    HRGN region = mw::MakeCornerRegion(rect, MulDiv(radius, dpi, 96), smooth);
                    RECT bounds = {};
                    CHECK(region && GetRgnBox(region, &bounds) != ERROR && EqualRect(&bounds, &rect));
                    int next = rect.top;
                    for (int i = 0; i < count; ++i) {
                        const RECT& r = bands[i];
                        const RECT& mirror = bands[count - i - 1];
                        CHECK(r.top == next && r.bottom > r.top && r.left < r.right);
                        CHECK(r.left - rect.left == rect.right - r.right && r.left == mirror.left);
                        CHECK(PtInRegion(region, r.left, r.top) && PtInRegion(region, r.right - 1, r.bottom - 1));
                        CHECK(!PtInRegion(region, r.left - 1, r.top) && !PtInRegion(region, r.right, r.bottom - 1));
                        CHECK(r.top - rect.top == rect.bottom - mirror.bottom);
                        next = r.bottom;
                        // The first included and the last excluded pixel must
                        // straddle the mathematical contour at both ends of a band.
                        for (int y : {r.top - rect.top, r.bottom - rect.top - 1}) {
                            const int row = y < h - 1 - y ? y : h - 1 - y;
                            const double extent = shape.extent;
                            if (!extent || row + 0.5 >= extent) { CHECK(r.left == rect.left); continue; }
                            const double v = 1 - (row + 0.5) / extent;
                            const double edge = extent * (1 - pow(1 - pow(v, shape.exponent), 1.0 / shape.exponent));
                            CHECK(fabs(r.left - rect.left - edge) <= 0.5001);
                        }
                    }
                    CHECK(next == rect.bottom);
                    CHECK(DeleteObject(region));
                }
            }
        }
    }
}

void TestModernLamp() {
    GenieParams g = {};
    g.style = kGenieModern;
    g.win = {100, 200, 800, 600};
    g.icon = {1100, 1000, 32, 0};

    // The WPF preview checks the same three points, away from mesh seams.
    const float samples[][3] = {{0.25f, 618.23020f, 673.24204f}, {0.5f, 919.61066f, 784.29652f},
                                {0.75f, 1058.77747f, 912.24306f}};
    for (const auto& sample : samples) {
        float x, y;
        GenieVertex(g, 0.3f, 0.65f, GenieProgress(g, false, sample[0]), &x, &y);
        CHECK(fabsf(x - sample[1]) < 0.002f && fabsf(y - sample[2]) < 0.002f);
    }

    // A speed discontinuity at the old 30% hand-off would produce a
    // large second difference even a millisecond apart.
    for (float p : {0.25f, 0.30f, 0.39f, 0.50f, 0.75f}) {
        float x0, x1, x2, y0, y1, y2;
        GenieVertex(g, 0, 1, p - 0.001f, &x0, &y0);
        GenieVertex(g, 0, 1, p, &x1, &y1);
        GenieVertex(g, 0, 1, p + 0.001f, &x2, &y2);
        CHECK(fabsf(x2 - 2 * x1 + x0) < 0.03f && fabsf(y2 - 2 * y1 + y0) < 0.03f);
    }

    // Above, below, left, right, overlapping and flush with an edge. In dock
    // coordinates the sheet must stay upright even on a different monitor.
    const Geometry docks[] = {{1100, 1000, 32, 0}, {-1400, -180, 48, 0}, {-150, 100, 32, 1},
                              {2600, -420, 40, 1}, {620, 480, 36, 0}, {100, 350, 28, 1}};
    for (const Geometry& dock : docks) {
        g.icon = dock;
        const bool side = dock.height > 0;
        const float target = side ? dock.x : dock.y;
        const float center = side ? dock.y : dock.x;
        const bool before = target < 500;
        float previousFade = 1;
        for (int step = 0; step <= 128; ++step) {
            const float p = step / 128.0f;
            const float t = GenieProgress(g, false, p);
            CHECK(t == GenieProgress(g, true, 1 - p));
            const float fade = GenieFade(g, t);
            CHECK(fade <= previousFade && fade >= 0);
            previousFade = fade;
            float lastRow = 0, lastSpan = 0;
            for (int row = 0; row <= 32; ++row) {
                const float v = row / 32.0f;
                float lo, hi, a, b;
                if (side) {
                    GenieVertex(g, v, 0, t, &a, &lo);
                    GenieVertex(g, v, 1, t, &b, &hi);
                } else {
                    GenieVertex(g, 0, v, t, &lo, &a);
                    GenieVertex(g, 1, v, t, &hi, &b);
                }
                CHECK(hi > lo && a == b);
                if (row && step < 128) CHECK(a > lastRow);
                // The edge nearest the icon always contracts at least as far.
                if (row) CHECK(before ? hi - lo >= lastSpan - 0.002f : hi - lo <= lastSpan + 0.002f);
                lastRow = a;
                lastSpan = hi - lo;
                if (step == 0) CHECK(a == (side ? 100 + v * 800 : 200 + v * 600));
                if (step == 128) CHECK(a == target && lo == center - dock.width / 2 && hi == center + dock.width / 2);
            }
            if (step <= 96) CHECK(!GenieFrameDegenerate(g, t));
        }
        CHECK(GenieFrameDegenerate(g, 1));
    }
}

void TestSun() {
    auto within = [](double got, double want) { return fabs(got - want) <= 3; };
    double rise = 0, set = 0;
    // Warsaw, midsummer: 04:14 and 21:01 summer time.
    CHECK(sun::Times(52.23, 21.01, 2026, 6, 21, &rise, &set) == sun::Day::Normal);
    CHECK(within(rise, 2 * 60 + 14) && within(set, 19 * 60 + 1));
    // Warsaw, midwinter: 07:43 and 15:25 winter time.
    CHECK(sun::Times(52.23, 21.01, 2026, 12, 21, &rise, &set) == sun::Day::Normal);
    CHECK(within(rise, 6 * 60 + 43) && within(set, 14 * 60 + 25));
    // Sydney in January: 06:01 and 20:10 summer time, so it rises on the UTC day before.
    CHECK(sun::Times(-33.87, 151.21, 2026, 1, 15, &rise, &set) == sun::Day::Normal);
    CHECK(within(rise, -(4 * 60 + 59)) && within(set, 9 * 60 + 10));
    // Los Angeles: it sets after midnight UTC.
    CHECK(sun::Times(34.05, -118.24, 2026, 3, 20, &rise, &set) == sun::Day::Normal);
    CHECK(within(rise, 13 * 60 + 57) && within(set, 26 * 60 + 5));
    // Tromsø: midnight sun and polar night.
    CHECK(sun::Times(69.65, 18.96, 2026, 6, 21, &rise, &set) == sun::Day::PolarDay);
    CHECK(sun::Times(69.65, 18.96, 2026, 12, 21, &rise, &set) == sun::Day::PolarNight);
}

}  // namespace

int RunSettingsWriter(const wchar_t* token);
bool TestPublishedRelease(HANDLE file, HANDLE cancel);

int VerifyPublishedRelease() {
    const wchar_t* environment = _wgetenv(L"LAMPWIN_RUNNER_ENVIRONMENT");
    if (!environment || wcscmp(environment, L"github-hosted") || !_wgetenv(L"GITHUB_ACTIONS")) return 2;
    wchar_t temp[MAX_PATH], name[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, temp) || !GetTempFileNameW(temp, L"mwu", 0, name)) return 3;
    HANDLE file = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file == INVALID_HANDLE_VALUE) return 4;
    HANDLE cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bool ok = cancel && TestPublishedRelease(file, cancel);
    if (cancel) CloseHandle(cancel);
    CloseHandle(file);
    return ok ? 0 : 5;
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 2 && wcscmp(argv[1], L"--check-release") == 0) return VerifyPublishedRelease();
    if (argc == 3 && wcscmp(argv[1], L"--installer-result") == 0) return _wtoi(argv[2]);
    if (argc == 3 && wcscmp(argv[1], L"--writer") == 0) return RunSettingsWriter(argv[2]);
    TestVersions();
    TestRelease();
    TestSums();
    TestHosts();
    TestCheckOutcome();
    TestUpdateTransfer();
    TestInstallerExit();
    TestLanguages();
    TestProgramLists();
    TestJson();
    TestSettingsFiles();
    TestPendingLookup();
    TestNotes();
    TestActivation();
    TestChannelHandoff();
    TestMaintenance();
    TestWindowWorker();
    TestWidgetGrid();
    TestWidgetNames();
    TestCountdown();
    TestMediaAppName();
    TestForecast();
    TestLocation();
    TestCaptureAlpha();
    TestGenieCurves();
    TestCornerBands();
    TestModernLamp();
    TestSun();
    CHECK(Overview::TabTarget(0, -1, false) == -1);
    CHECK(Overview::TabTarget(1, -1, true) == 0);
    CHECK(Overview::TabTarget(5, -1, false) == 0);
    CHECK(Overview::TabTarget(5, -1, true) == 4);
    CHECK(Overview::TabTarget(5, 0, true) == 4);
    CHECK(Overview::TabTarget(5, 4, false) == 0);
    CHECK(Overview::TabTarget(5, 2, true) == 1);
    if (g_failures) {
        fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    printf("all unit tests passed\n");
    return 0;
}
