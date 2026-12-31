// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#include "host/updater.h"
#include "common/names.h"
#include <system_error>
#include <bcrypt.h>
#include <stdio.h>
#include <wctype.h>
#include <winhttp.h>
#include <vector>
#include "host/json.h"
#include "host/log.h"
#include "host/update_transfer.h"
#include "version.h"

namespace {

const wchar_t kUserAgent[] = L"MacWin/" MACWIN_VERSION_W L" (+https://github.com/IMoggsYou/Lampwin)";
// The repository was called MacWin before it became Lampwin. Versions up to 1.4.0 still
// ask the old address (GitHub redirects it) and may be handed links under either name.
const wchar_t kLatestReleaseUrl[] = L"https://api.github.com/repos/IMoggsYou/Lampwin/releases/latest";
const wchar_t* const kDownloadPrefixes[] = {
    L"https://github.com/IMoggsYou/MacWin/releases/download/",
    L"https://github.com/IMoggsYou/Lampwin/releases/download/",
};

bool IsReleaseDownload(const std::wstring& url, const std::wstring& tag, const std::wstring& name) {
    for (const wchar_t* prefix : kDownloadPrefixes) {
        if (url == prefix + tag + L"/" + name) return true;
    }
    return false;
}
const size_t kMaxApiBytes = 1u << 20;
const size_t kMaxInstallerBytes = 256u << 20;
// Release notes are a few kilobytes; anything longer is cut (the settings window
// links to the release page anyway).
const size_t kMaxNotesChars = 32 * 1024;
// Scheduled checks: once a day (a little less, so the timer never just misses it).
const ULONGLONG kCheckIntervalMs = 20ull * 60 * 60 * 1000;

std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = (wchar_t)towlower(c);
    return s;
}

std::wstring Widen(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring out((size_t)n, L'\0');
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &out[0], n);
    return out;
}

std::string Narrow(const std::wstring& s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string out((size_t)n, '\0');
    if (n) WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &out[0], n, nullptr, nullptr);
    return out;
}

// Only plain release file names ever become paths on disk.
bool IsSafeFileName(const std::wstring& name) {
    if (name.empty() || name.size() > 100 || name[0] == L'.') return false;
    for (wchar_t c : name) {
        if (!iswalnum(c) && c != L'.' && c != L'-' && c != L'_') return false;
    }
    return true;
}

bool IsVersion(const std::wstring& v) {
    size_t i = 0;
    for (int field = 0; field < 3; ++field) {
        if (field && (i == v.size() || v[i++] != L'.')) return false;
        size_t start = i;
        unsigned value = 0;
        while (i < v.size() && v[i] >= L'0' && v[i] <= L'9') {
            value = value * 10 + (v[i++] - L'0');
            if (value > 65535) return false;
        }
        if (i == start || (i - start > 1 && v[start] == L'0')) return false;
    }
    return i == v.size();
}

std::wstring NowIso(ULONGLONG* filetime) {
    SYSTEMTIME st;
    GetSystemTime(&st);
    FILETIME ft;
    SystemTimeToFileTime(&st, &ft);
    if (filetime) *filetime = ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    wchar_t buf[32];
    swprintf(buf, 32, L"%04u-%02u-%02uT%02u:%02u:%02uZ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
             st.wSecond);
    return buf;
}

ULONGLONG ParseIso(const std::wstring& iso) {
    SYSTEMTIME st = {};
    unsigned y, mo, d, h, mi, s;
    if (swscanf(iso.c_str(), L"%u-%u-%uT%u:%u:%uZ", &y, &mo, &d, &h, &mi, &s) != 6) return 0;
    st.wYear = (WORD)y;
    st.wMonth = (WORD)mo;
    st.wDay = (WORD)d;
    st.wHour = (WORD)h;
    st.wMinute = (WORD)mi;
    st.wSecond = (WORD)s;
    FILETIME ft;
    if (!SystemTimeToFileTime(&st, &ft)) return 0;
    return ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
}

ULONGLONG NowFiletime() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
}

// One HTTPS GET. The body goes to `body` (up to `cap` bytes) or, with `file`, to that
// file. Redirects are followed (GitHub sends downloads to its CDN); the host the data
// finally came from must be trusted.
bool HttpGet(const std::wstring& url, size_t cap, std::string* body, HANDLE file, HANDLE cancel, DWORD* statusOut) {
    if (WaitForSingleObject(cancel, 0) != WAIT_TIMEOUT) return false;
    URL_COMPONENTS uc = {sizeof(uc)};
    wchar_t host[256] = L"", path[2048] = L"";
    uc.lpszHostName = host;
    uc.dwHostNameLength = ARRAYSIZE(host);
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = ARRAYSIZE(path);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS ||
        !IsTrustedDownloadHost(host)) {
        return false;
    }

    HINTERNET session = WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (!session) {
        session = WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    }
    if (!session) return false;
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
        protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    }
    WinHttpSetTimeouts(session, 10000, 15000, 30000, 30000);

    bool ok = false;
    HINTERNET connect = WinHttpConnect(session, host, uc.nPort, 0);
    HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                                     WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                : nullptr;
    if (request) {
        DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
        WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects));
        WinHttpAddRequestHeaders(request, L"Accept: application/vnd.github+json, application/octet-stream",
                                 (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
        DWORD status = 0, size = sizeof(status);
        auto* transfer = UpdateTransfer::Attach(request);
        if (transfer && WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA,
                                           0, 0, reinterpret_cast<DWORD_PTR>(transfer)) &&
            transfer->Wait(cancel, WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE) &&
            WinHttpReceiveResponse(request, nullptr) &&
            transfer->Wait(cancel, WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE) &&
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) {
            if (statusOut) *statusOut = status;
            // Where the data really comes from after the redirects.
            wchar_t finalUrl[4096] = L"";
            DWORD urlBytes = sizeof(finalUrl);
            URL_COMPONENTS fc = {sizeof(fc)};
            wchar_t finalHost[256] = L"";
            fc.lpszHostName = finalHost;
            fc.dwHostNameLength = ARRAYSIZE(finalHost);
            bool trusted = WinHttpQueryOption(request, WINHTTP_OPTION_URL, finalUrl, &urlBytes) &&
                           WinHttpCrackUrl(finalUrl, 0, 0, &fc) && fc.nScheme == INTERNET_SCHEME_HTTPS &&
                           IsTrustedDownloadHost(finalHost);
            if (status == 200 && trusted) {
                DWORD expected = 0, length = sizeof(expected);
                bool known = WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                                 WINHTTP_HEADER_NAME_BY_INDEX, &expected, &length, WINHTTP_NO_HEADER_INDEX);
                ok = known ? expected <= cap : GetLastError() == ERROR_WINHTTP_HEADER_NOT_FOUND;
                size_t total = 0;
                while (ok) {
                    if (WaitForSingleObject(cancel, 0) != WAIT_TIMEOUT ||
                        !WinHttpReadData(request, transfer->buffer, sizeof(transfer->buffer), nullptr) ||
                        !transfer->Wait(cancel, WINHTTP_CALLBACK_STATUS_READ_COMPLETE)) {
                        ok = false;
                        break;
                    }
                    DWORD read = transfer->bytes;
                    if (read == 0) break;
                    total += read;
                    if (total > cap || (known && total > expected)) {
                        ok = false;
                        break;
                    }
                    if (file) {
                        DWORD written = 0;
                        if (!WriteFile(file, transfer->buffer, read, &written, nullptr) || written != read) {
                            ok = false;
                            break;
                        }
                    } else {
                        body->append(transfer->buffer, read);
                    }
                }
                if (known && total != expected) ok = false;
            } else if (!trusted) {
                Log(L"update: refused data from %ls", finalUrl);
            }
        }
    }
    DWORD error = ok ? ERROR_SUCCESS : GetLastError();
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    SetLastError(error);
    return ok;
}

bool Sha256File(HANDLE f, std::wstring* hex) {
    if (f == INVALID_HANDLE_VALUE) return false;
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) &&
              BCRYPT_SUCCESS(BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0));
    std::vector<unsigned char> buf(256 * 1024);
    while (ok) {
        DWORD read = 0;
        if (!ReadFile(f, buf.data(), (DWORD)buf.size(), &read, nullptr)) ok = false;
        if (!ok || read == 0) break;
        ok = BCRYPT_SUCCESS(BCryptHashData(hash, buf.data(), read, 0));
    }
    unsigned char digest[32];
    ok = ok && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0));
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) return false;
    hex->clear();
    for (unsigned char b : digest) {
        wchar_t two[3];
        swprintf(two, 3, L"%02x", b);
        *hex += two;
    }
    return true;
}

std::wstring UpdatesDir() {
    std::wstring dir = LocalDataDir() + L"\\updates" MACWIN_FILE_SUFFIX;
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring StatePath() {
    return LocalDataDir() + L"\\update" MACWIN_FILE_SUFFIX L".json";
}

}  // namespace

#ifdef MACWIN_UPDATE_TEST
// The manual Build workflow exercises the public release read path in isolation.
// The caller supplies a delete-on-close temporary file. No installer is launched.
bool TestPublishedRelease(HANDLE file, HANDLE cancel) {
    std::string body, sums;
    Release rel;
    DWORD status = 0;
    if (!HttpGet(kLatestReleaseUrl, kMaxApiBytes, &body, nullptr, cancel, &status) ||
        !ParseLatestRelease(Widen(body), &rel)) {
        printf("Release metadata unavailable or invalid (HTTP %lu, error %lu)\n", status, GetLastError());
        return false;
    }
    if (!HttpGet(rel.sumsUrl, 64 * 1024, &sums, nullptr, cancel, &status)) {
        printf("Checksum download failed (HTTP %lu, error %lu)\n", status, GetLastError());
        return false;
    }
    auto expected = FindSha256(sums, rel.installerName);
    std::wstring actual;
    if (expected.empty() || !HttpGet(rel.installerUrl, kMaxInstallerBytes, nullptr, file, cancel, &status) ||
        !SetFilePointerEx(file, {}, nullptr, FILE_BEGIN) || !Sha256File(file, &actual) || actual != expected) {
        printf("Installer transfer or verification failed (HTTP %lu, error %lu)\n", status, GetLastError());
        return false;
    }
    printf("Verified public Lampwin %ls through the updater without running the installer.\n", rel.version.c_str());
    return true;
}
#endif

// ---------------------------------------------------------------------------
// Pure helpers
// ---------------------------------------------------------------------------

bool MayInstallUpdate(const std::wstring& version, const std::wstring& requested, bool check, bool automatic) {
    return !version.empty() && (requested.empty() ? check && automatic : version == requested);
}

std::wstring RestartUpdateStatus(const std::wstring& status, const std::wstring& from, const std::wstring& to,
                                 const std::wstring& current, bool checked) {
    if (status == L"installing") {
        return IsVersion(from) && IsVersion(to) && to == current && CompareVersions(from, current) < 0
                   ? L"upToDate" : L"failedInstall";
    }
    if (status == L"failedInstall" || status == L"downloading") return L"failedInstall";
    return checked && status == L"upToDate" ? L"upToDate" : L"idle";
}

int CompareVersions(const std::wstring& a, const std::wstring& b) {
    auto parts = [](const std::wstring& v, unsigned out[4], bool* pre) {
        size_t i = (!v.empty() && (v[0] == L'v' || v[0] == L'V')) ? 1 : 0;
        *pre = false;
        for (int p = 0; p < 4; ++p) {
            out[p] = 0;
            while (i < v.size() && iswdigit(v[i])) out[p] = out[p] * 10 + (unsigned)(v[i++] - L'0');
            if (i < v.size() && v[i] == L'.') {
                ++i;
                continue;
            }
            for (int q = p + 1; q < 4; ++q) out[q] = 0;
            *pre = i < v.size() && v[i] == L'-';   // 1.2.0-beta comes before 1.2.0
            break;
        }
    };
    unsigned pa[4], pb[4];
    bool prea, preb;
    parts(a, pa, &prea);
    parts(b, pb, &preb);
    for (int i = 0; i < 4; ++i) {
        if (pa[i] != pb[i]) return pa[i] < pb[i] ? -1 : 1;
    }
    if (prea != preb) return prea ? -1 : 1;
    return 0;
}

bool ParseLatestRelease(const std::wstring& text, Release* out) {
    json::Value root;
    if (!json::Parse(text, &root) || root.type != json::Value::Object) return false;
    if (root.GetBool(L"draft", false) || root.GetBool(L"prerelease", false)) return false;
    const json::Value* tag = root.Get(L"tag_name");
    const json::Value* page = root.Get(L"html_url");
    const json::Value* assets = root.Get(L"assets");
    if (!tag || tag->type != json::Value::String || !assets || assets->type != json::Value::Array) return false;
    Release r;
    r.version = tag->str;
    if (!r.version.empty() && (r.version[0] == L'v' || r.version[0] == L'V')) r.version.erase(0, 1);
    if (!IsVersion(r.version)) return false;
    if (page && page->type == json::Value::String && page->str.rfind(L"https://github.com/", 0) == 0) {
        r.notesUrl = page->str;
    }
    if (const json::Value* body = root.Get(L"body"); body && body->type == json::Value::String) {
        // The changelog section, without the download footer the release workflow adds
        // after a "---" line.
        std::wstring notes = body->str;
        for (size_t at = 0; at < notes.size();) {
            size_t end = notes.find(L'\n', at);
            if (end == std::wstring::npos) end = notes.size();
            std::wstring line = notes.substr(at, end - at);
            while (!line.empty() && (line.back() == L'\r' || line.back() == L' ')) line.pop_back();
            if (line == L"---") {
                notes.resize(at);
                break;
            }
            at = end + 1;
        }
        while (!notes.empty() && iswspace(notes.back())) notes.pop_back();
        if (notes.size() > kMaxNotesChars) notes.resize(kMaxNotesChars);
        r.notes = notes;
    }
    const std::wstring installerName = L"MacWinSetup-" + r.version + L".exe";
    for (const json::Value& asset : assets->items) {
        const json::Value* name = asset.Get(L"name");
        const json::Value* url = asset.Get(L"browser_download_url");
        if (!name || name->type != json::Value::String || !url || url->type != json::Value::String) continue;
        if (!IsSafeFileName(name->str)) continue;
        std::wstring lower = Lower(name->str);
        if (lower == L"sha256sums.txt") {
            if (!r.sumsUrl.empty() || name->str != L"SHA256SUMS.txt" ||
                !IsReleaseDownload(url->str, tag->str, name->str)) return false;
            r.sumsUrl = url->str;
        } else if (lower.rfind(L"macwinsetup-", 0) == 0 && lower.size() > 4 &&
                   lower.compare(lower.size() - 4, 4, L".exe") == 0) {
            if (!r.installerUrl.empty() || name->str != installerName ||
                !IsReleaseDownload(url->str, tag->str, name->str)) return false;
            r.installerName = name->str;
            r.installerUrl = url->str;
        }
    }
    if (r.installerUrl.empty() || r.sumsUrl.empty()) return false;
    *out = r;
    return true;
}

std::wstring FindSha256(const std::string& sums, const std::wstring& fileName) {
    std::wstring text = Widen(sums), want = Lower(fileName), result;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find(L'\n', pos);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(pos, end - pos);
        pos = end + 1;
        while (!line.empty() && (line.back() == L'\r' || line.back() == L' ')) line.pop_back();
        if (line.size() < 66) continue;
        std::wstring hash = Lower(line.substr(0, 64));
        size_t name = line.find_first_not_of(L" *", 64);
        if (name == std::wstring::npos || Lower(line.substr(name)) != want) continue;
        bool hex = true;
        for (wchar_t c : hash) hex = hex && iswxdigit(c);
        if (!hex || !result.empty() || line[64] != L' ') return L"";
        result = hash;
    }
    return result;
}

bool IsTrustedDownloadHost(const std::wstring& rawHost) {
    std::wstring host = Lower(rawHost);
    const std::wstring cdn = L".githubusercontent.com";
    return host == L"github.com" || host == L"api.github.com" ||
           (host.size() > cdn.size() && host.compare(host.size() - cdn.size(), cdn.size(), cdn) == 0);
}

// ---------------------------------------------------------------------------
// Updater
// ---------------------------------------------------------------------------

void Updater::Start(HWND notify, UINT msg, const std::wstring& statePath) {
    if (thread_.joinable()) return;
    statePath_ = statePath.empty() ? StatePath() : statePath;
    stop_ = false;
    notify_ = notify;
    msg_ = msg;
    LoadState();
    // The file may still say "installing" (written by the version before this update) or
    // "checking": the settings window shows what is true now.
    SaveState();
    wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    cancel_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (wake_ && cancel_) {
        try {
            thread_ = std::thread([this] { ThreadMain(); });
            return;
        } catch (const std::system_error&) {
            // Release both events through the common failure path.
        }
    }
    if (wake_) CloseHandle(wake_);
    if (cancel_) CloseHandle(cancel_);
    wake_ = cancel_ = nullptr;
    Log(L"update: worker unavailable");
    SetStatus(L"failed");
}

void Updater::Stop() {
    if (!thread_.joinable()) return;
    stop_ = true;
    SetEvent(cancel_);
    SetEvent(wake_);
    thread_.join();
    // Setup normally waits for this process to exit before replacing the files.
    // Never join the installer or report that normal shutdown as a failed update.
    if (HANDLE process = installer_.exchange(nullptr)) CloseHandle(process);
    ReleaseInstaller(false);
    CloseHandle(wake_);
    CloseHandle(cancel_);
    wake_ = cancel_ = nullptr;
}

void Updater::Check(bool manual) {
    if (!wake_ || stop_) {
        if (manual) SetStatus(L"failed");
        return;
    }
    if (!manual) {
        AcquireSRWLockShared(&lock_);
        ULONGLONG last = lastCheckFiletime_;
        ReleaseSRWLockShared(&lock_);
        ULONGLONG now = NowFiletime();
        if (last && now > last && (now - last) / 10000 < kCheckIntervalMs) return;
    }
    if (manual) InterlockedExchange(&wantCheck_, 2);
    else InterlockedCompareExchange(&wantCheck_, 1, 0);
    SetEvent(wake_);
}

void Updater::Download() {
    if (!wake_ || stop_) {
        SetFailed();
        return;
    }
    AcquireSRWLockExclusive(&lock_);
    bool ready = (status_ == L"available" || status_ == L"failedInstall") && !available_.version.empty();
    if (ready) status_ = L"downloading";
    ReleaseSRWLockExclusive(&lock_);
    if (!ready) return;
    InterlockedExchange(&wantDownload_, 1);
    SetEvent(wake_);
}

std::wstring Updater::Status() {
    AcquireSRWLockShared(&lock_);
    std::wstring s = status_;
    ReleaseSRWLockShared(&lock_);
    return s;
}

Release Updater::Available() {
    AcquireSRWLockShared(&lock_);
    Release r = available_;
    ReleaseSRWLockShared(&lock_);
    return r;
}

std::wstring Updater::InstallerPath() {
    AcquireSRWLockShared(&lock_);
    std::wstring p = installerPath_;
    ReleaseSRWLockShared(&lock_);
    return p;
}

void Updater::ReleaseInstaller(bool deferred) {
    AcquireSRWLockExclusive(&lock_);
    HANDLE file = verifiedFile_;
    verifiedFile_ = INVALID_HANDLE_VALUE;
    installerPath_.clear();
    ReleaseSRWLockExclusive(&lock_);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    if (deferred) SetStatus(L"available", false);
}

bool Updater::ShouldNotify() {
    AcquireSRWLockExclusive(&lock_);
    bool notify = status_ == L"available" && !available_.version.empty() && notifiedVersion_ != available_.version;
    if (notify) notifiedVersion_ = available_.version;
    ReleaseSRWLockExclusive(&lock_);
    if (notify) SaveState();
    return notify;
}

std::wstring Updater::UpdatedFrom() {
    AcquireSRWLockExclusive(&lock_);
    std::wstring from;
    from.swap(updatedFrom_);
    ReleaseSRWLockExclusive(&lock_);
    return from;
}

bool Updater::SetInstalling() {
    // ShellExecuteEx may pump messages while waiting for consent.
    // A reentrant request must not overwrite the in-flight install.
    if (installer_.load() || Status() == L"installing") return false;
    if (!wake_ || stop_ || !SetStatus(L"installing")) {
        SetFailed();
        return false;
    }
    return true;
}

void Updater::ObserveInstaller(HANDLE process) {
    HANDLE empty = nullptr;
    if (!process || process == INVALID_HANDLE_VALUE || !wake_ || stop_ ||
        !installer_.compare_exchange_strong(empty, process)) {
        if (process && process != INVALID_HANDLE_VALUE) CloseHandle(process);
        Log(L"update: no installer process to observe");
        // The shell reported success. Without a handle we cannot tell whether
        // setup is still replacing files. Keep the restart check armed.
        return;
    }
    SetEvent(wake_);
}

void Updater::SetFailed() {
    SetStatus(L"failedInstall");
}

void Updater::ThreadMain() {
    while (!stop_) {
        HANDLE handles[] = {wake_, installer_.load()};
        DWORD wait = WaitForMultipleObjects(handles[1] ? 2 : 1, handles, FALSE, INFINITE);
        if (stop_) break;
        if (wait == WAIT_OBJECT_0 + 1) {
            // Even a zero exit code cannot confirm an update while the old
            // host still owns its executable. Success is checked on restart.
            DWORD code = 0;
            if (GetExitCodeProcess(handles[1], &code))
                Log(L"update: setup exited before host shutdown (%lu)", code);
            else Log(L"update: cannot read setup exit code (%lu)", GetLastError());
            CloseHandle(installer_.exchange(nullptr));
            if (!stop_) SetFailed();
            continue;
        }
        if (wait != WAIT_OBJECT_0) {
            Log(L"update: wait failed (%lu)", GetLastError());
            stop_ = true;
            SetStatus(L"failed");
            break;
        }
        if (stop_) break;
        if (LONG check = InterlockedExchange(&wantCheck_, 0)) DoCheck(check == 2);
        if (InterlockedExchange(&wantDownload_, 0)) DoDownload();
    }
}

std::wstring CheckOutcome(bool fetched, unsigned long http, bool parsed, bool newer, bool manual,
                          const std::wstring& before) {
    if (parsed) return newer ? L"available" : L"upToDate";
    if (http == 404) return L"upToDate";   // nothing released yet
    // A release that can't be used (no installer or checksums in it, or files outside this
    // project) is not "up to date": the user is told so instead of seeing the old version
    // called current. A failed scheduled check leaves the last result shown.
    if (!manual) return before == L"checking" ? L"idle" : before;
    return fetched ? L"unusable" : L"failed";
}

void Updater::DoCheck(bool manual) {
    AcquireSRWLockExclusive(&lock_);
    std::wstring before = status_;
    const bool busy = before == L"downloading" || before == L"installing";
    if (!busy) status_ = L"checking";
    ReleaseSRWLockExclusive(&lock_);
    if (busy) return;
    SaveState();
    if (manual && notify_) PostMessageW(notify_, msg_, kStateChanged, 0);
    std::string body;
    DWORD http = 0;
    Release rel;
    bool ok = HttpGet(kLatestReleaseUrl, kMaxApiBytes, &body, nullptr, cancel_, &http);
    DWORD err = ok ? 0 : GetLastError();
    bool parsed = ok && ParseLatestRelease(Widen(body), &rel);
    bool newer = parsed && CompareVersions(rel.version, MACWIN_VERSION_W) > 0;
    std::wstring status = CheckOutcome(ok, http, parsed, newer, manual, before);
    if (!parsed) {
        if (ok) Log(L"update: the latest release has no installer and checksums from this project (HTTP %lu)", http);
        else if (http == 404) Log(L"update: nothing released yet");
        else Log(L"update: check failed (HTTP %lu, error %lu)", http, err);
    }
    const bool fresh = parsed || http == 404;
    if (fresh) {
        AcquireSRWLockExclusive(&lock_);
        lastCheck_ = NowIso(&lastCheckFiletime_);
        available_ = newer ? rel : Release();
        ReleaseSRWLockExclusive(&lock_);
        Log(L"update: latest %ls, this is %ls", parsed ? rel.version.c_str() : L"-", MACWIN_VERSION_W);
    }
    if (newer && before == L"failedInstall" && !manual) {
        // Make retry available without automatically repeating a failed installation at logon.
        SetStatus(L"failedInstall");
    } else {
        SetStatus(status, fresh || manual);
    }
}

void Updater::DoDownload() {
    Release rel = Available();
    if (rel.version.empty()) return;
    SetStatus(L"downloading");

    std::string sums;
    std::wstring want;
    if (HttpGet(rel.sumsUrl, 64 * 1024, &sums, nullptr, cancel_, nullptr)) want = FindSha256(sums, rel.installerName);
    if (want.empty()) {
        Log(L"update: no SHA-256 for %ls in SHA256SUMS.txt", rel.installerName.c_str());
        SetStatus(L"failedInstall");
        return;
    }

    std::wstring dir = UpdatesDir();
    // Only our completed or partial downloads are disposable. Preserve installer
    // diagnostics and unrelated files in this directory.
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            std::wstring name = fd.cFileName;
            const std::wstring prefix = L"MacWinSetup-";
            if (name.ends_with(L".part")) name.resize(name.size() - 5);
            if (name.starts_with(prefix) && name.ends_with(L".exe") &&
                IsVersion(name.substr(prefix.size(), name.size() - prefix.size() - 4)))
                DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    std::wstring path = dir + L"\\" + rel.installerName;
    std::wstring partial = path + L".part";
    HANDLE file = CreateFileW(partial.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    bool ok = file != INVALID_HANDLE_VALUE &&
              HttpGet(rel.installerUrl, kMaxInstallerBytes, nullptr, file, cancel_, nullptr);
    std::wstring got;
    ok = ok && !stop_ && SetFilePointerEx(file, {}, nullptr, FILE_BEGIN) && Sha256File(file, &got) && got == want;
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);

    // Keep a read-only sharing handle on the exact bytes that will be launched.
    bool moved = ok && !stop_ && MoveFileExW(partial.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    HANDLE guard = moved ? CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr)
                         : INVALID_HANDLE_VALUE;
    ok = Sha256File(guard, &got);
    if (ok && got != want) {
        Log(L"update: SHA-256 mismatch for %ls (%ls, expected %ls)", rel.installerName.c_str(), got.c_str(),
            want.c_str());
        ok = false;
    }
    if (!ok || stop_) {
        if (guard != INVALID_HANDLE_VALUE) CloseHandle(guard);
        if (file != INVALID_HANDLE_VALUE) DeleteFileW(moved ? path.c_str() : partial.c_str());
        if (!stop_) Log(L"update: download of %ls failed", rel.installerName.c_str());
        SetStatus(L"failedInstall");
        return;
    }
    Log(L"update: %ls downloaded and verified", rel.installerName.c_str());
    AcquireSRWLockExclusive(&lock_);
    installerPath_ = path;
    verifiedFile_ = guard;
    ReleaseSRWLockExclusive(&lock_);
    if (!notify_ || !PostMessageW(notify_, msg_, kInstallerReady, 0)) {
        ReleaseInstaller(false);
        SetFailed();
    }
}

bool Updater::SetStatus(const std::wstring& status, bool notify) {
    AcquireSRWLockExclusive(&lock_);
    status_ = status;
    ReleaseSRWLockExclusive(&lock_);
    const bool saved = SaveState();
    if (notify && notify_) PostMessageW(notify_, msg_, kStateChanged, 0);
    return saved;
}

void Updater::LoadState() {
    std::wstring text;
    HANDLE f = CreateFileW(statePath_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        // Room for the release notes (kMaxNotesChars, escaped) and the rest.
        std::string buf(256 * 1024, '\0');
        DWORD read = 0;
        if (ReadFile(f, &buf[0], (DWORD)buf.size(), &read, nullptr)) text = Widen(buf.substr(0, read));
        CloseHandle(f);
    }
    json::Value root;
    if (text.empty() || !json::Parse(text, &root) || root.type != json::Value::Object) return;
    auto str = [&](const wchar_t* key) {
        const json::Value* v = root.Get(key);
        return v && v->type == json::Value::String ? v->str : std::wstring();
    };
    lastCheck_ = str(L"lastCheck");
    lastCheckFiletime_ = ParseIso(lastCheck_);
    notifiedVersion_ = str(L"notifiedVersion");
    // Just updated: the installer ran and this is the version it installed.
    std::wstring from = str(L"installingFrom"), to = str(L"installingTo");
    const auto previous = str(L"status");
    status_ = RestartUpdateStatus(previous, from, to, MACWIN_VERSION_W, lastCheckFiletime_ != 0);
    if (previous == L"installing" && status_ == L"upToDate") updatedFrom_ = from;
    if (status_ == L"idle" || status_ == L"failedInstall") lastCheckFiletime_ = 0;
}

bool Updater::SaveState() {
    if (statePath_.empty()) return false;
    static SRWLOCK fileLock = SRWLOCK_INIT;
    AcquireSRWLockExclusive(&fileLock);   // order snapshots as well as file replacement
    AcquireSRWLockShared(&lock_);
    const bool startingSetup = status_ == L"installing";
    std::wstring t = L"{\n";
    t += L"  \"status\": " + json::Quote(status_) + L",\n";
    t += L"  \"current\": " + json::Quote(MACWIN_VERSION_W) + L",\n";
    t += L"  \"latest\": " + json::Quote(available_.version) + L",\n";
    t += L"  \"notesUrl\": " + json::Quote(available_.notesUrl) + L",\n";
    t += L"  \"notes\": " + json::Quote(available_.notes) + L",\n";
    t += L"  \"lastCheck\": " + json::Quote(lastCheck_) + L",\n";
    t += L"  \"notifiedVersion\": " + json::Quote(notifiedVersion_);
    if (status_ == L"installing") {
        t += L",\n  \"installingFrom\": " + json::Quote(MACWIN_VERSION_W);
        t += L",\n  \"installingTo\": " + json::Quote(available_.version);
    }
    t += L"\n}\n";
    ReleaseSRWLockShared(&lock_);

    std::string bytes = Narrow(t);
    const auto& path = statePath_;
    std::wstring tmp = path + L".tmp";
    bool saved = false;
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        bool ok = WriteFile(f, bytes.data(), (DWORD)bytes.size(), &written, nullptr) && written == bytes.size();
        if (ok && startingSetup) ok = FlushFileBuffers(f);
        CloseHandle(f);
        saved = ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        if (!saved) {
            Log(L"update: state write failed (%lu)", GetLastError());
            DeleteFileW(tmp.c_str());
        }
    } else {
        Log(L"update: cannot save state (%lu)", GetLastError());
    }
    ReleaseSRWLockExclusive(&fileLock);
    return saved;
}
