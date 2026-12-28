// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#include "host/settings_store.h"
#include <stdio.h>
#include <wctype.h>
#include <algorithm>
#include "common/names.h"
#include "common/strutil.h"
#include "host/json.h"
#include "host/log.h"
#include "host/widgets/widget_layout.h"

bool ProgramListFits(const std::vector<std::wstring>& items) {
    size_t left = MACWIN_LIST_CHARS - 1;   // final empty entry
    for (const auto& item : items) {
        if (item.empty() || item.size() >= left || item.find(L'\0') != std::wstring::npos ||
            item.find_first_not_of(L" \t\r\n") == std::wstring::npos) return false;
        left -= item.size() + 1;
    }
    return true;
}

SettingsChanges::SettingsChanges(const HostSettings& a, const HostSettings& b) {
    language = a.language != b.language;
    policy = a.devMode != b.devMode || a.devAllowlist != b.devAllowlist || a.noInject != b.noInject;
    frames = policy || a.enabled != b.enabled || a.genie.excluded != b.genie.excluded ||
             a.genie.cornerRadius != b.genie.cornerRadius || a.genie.cornerSmoothing != b.genie.cornerSmoothing ||
             a.genie.windowBorders != b.genie.windowBorders || a.appIcons != b.appIcons ||
             a.iconAssignments != b.iconAssignments;
    publish = frames || a.genie != b.genie;
    tray = language || a.enabled != b.enabled || a.devMode != b.devMode;
    widgets = language || a.widgets != b.widgets || a.island.youtube != b.island.youtube;
    island = language || a.island != b.island;
    desktop = a.desktop != b.desktop;
    appearance = a.appearance != b.appearance || a.widgets.place != b.widgets.place;
}

namespace {

bool ValidLists(const HostSettings& s) {
    return ProgramListFits(s.genie.excluded) && ProgramListFits(s.noInject) && ProgramListFits(s.devAllowlist);
}

bool ValidProgramList(const json::Value* list) {
    if (!list) return true;
    if (list->type != json::Value::Array) return false;
    std::vector<std::wstring> values;
    for (const auto& item : list->items) {
        if (item.type != json::Value::String) return false;
        values.push_back(item.str);
    }
    return ProgramListFits(values);
}

int Clamp(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = (wchar_t)towlower(c);
    return s;
}

// Entries separated by NUL, ended by an empty entry; never overruns the field.
void WriteList(wchar_t* dst, const std::vector<std::wstring>& items) {
    size_t pos = 0;
    for (const std::wstring& raw : items) {
        std::wstring item = Lower(raw);
        // All three lists were validated before the shared generation was opened.
        memcpy(dst + pos, item.c_str(), item.size() * sizeof(wchar_t));
        pos += item.size();
        dst[pos++] = 0;
    }
    while (pos < MACWIN_LIST_CHARS) dst[pos++] = 0;
}

constexpr DWORD kMaxSettingsBytes = 1u << 20;
enum class ReadStatus { Ok, Missing, Unreadable, TooLarge, Invalid };

ReadStatus ReadDocument(const std::wstring& path, json::Value* root) {
    // Shared for deleting too: the settings app replaces the file while MacWin may be reading it,
    // and the replace must not fail because of this read.
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_FILE_NOT_FOUND ? ReadStatus::Missing : ReadStatus::Unreadable;
    }
    LARGE_INTEGER size;
    bool ok = GetFileSizeEx(h, &size) != FALSE;
    if (ok && size.QuadPart > kMaxSettingsBytes) {
        CloseHandle(h);
        return ReadStatus::TooLarge;
    }
    std::string bytes;
    if (ok) {
        bytes.resize((size_t)size.QuadPart);
        DWORD read = 0;
        ok = bytes.empty() || (ReadFile(h, &bytes[0], (DWORD)bytes.size(), &read, nullptr) && read == bytes.size());
    }
    CloseHandle(h);
    if (!ok) return ReadStatus::Unreadable;
    size_t skip = (bytes.size() >= 3 && (unsigned char)bytes[0] == 0xEF && (unsigned char)bytes[1] == 0xBB &&
                   (unsigned char)bytes[2] == 0xBF) ? 3 : 0;
    std::wstring text(bytes.size() - skip, L'\0');
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data() + skip, (int)text.size(),
                                text.data(), (int)text.size());
    if (!n) return ReadStatus::Invalid;
    text.resize(n);
    if (!json::Parse(text, root) || root->type != json::Value::Object) return ReadStatus::Invalid;
    const auto* genie = root->Get(L"genie");
    if (!ValidProgramList(root->Get(L"devAllowlist")) || !ValidProgramList(root->Get(L"noInject")) ||
        (genie && (genie->type != json::Value::Object || !ValidProgramList(genie->Get(L"excludedPrograms")))))
        return ReadStatus::Invalid;
    return ReadStatus::Ok;
}

// Both writers use an exclusive, non-blocking file handle. A crash releases
// the handle automatically. The zero-length lock file can safely stay in place.
class SettingsWriteLock {
public:
    explicit SettingsWriteLock(const std::wstring& path)
        : file_(CreateFileW((path + L".lock").c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr)) {}
    ~SettingsWriteLock() { if (Acquired()) CloseHandle(file_); }
    SettingsWriteLock(const SettingsWriteLock&) = delete;
    SettingsWriteLock& operator=(const SettingsWriteLock&) = delete;
    bool Acquired() const { return file_ != INVALID_HANDLE_VALUE; }
private:
    HANDLE file_;
};

// settings.json names of MW_EFFECT_*.
const wchar_t* const kEffectNames[MW_EFFECT_COUNT] = {L"system", L"genie", L"shatter", L"fragments", L"zoom"};

int EffectFromJson(const json::Value* v, int fallback) {
    if (!v || v->type != json::Value::String) return fallback;
    for (int i = 0; i < MW_EFFECT_COUNT; ++i) {
        if (v->str == kEffectNames[i]) return i;
    }
    return fallback;
}

// settings.json names of the genie styles (GenieStyle).
const wchar_t* const kStyleNames[] = {L"modern", L"classic", L"scale"};

int StyleFromJson(const json::Value* v, int fallback) {
    if (!v || v->type != json::Value::String) return fallback;
    for (int i = 0; i < (int)(sizeof(kStyleNames) / sizeof(kStyleNames[0])); ++i) {
        if (v->str == kStyleNames[i]) return i;
    }
    return fallback;
}

// settings.json names of CornerAction and of the corners.
const wchar_t* const kCornerActionNames[(int)CornerAction::Count] = {
    L"none", L"overview", L"desktop", L"taskView", L"start", L"notifications", L"lock", L"displayOff", L"screenSaver"};
const wchar_t* const kCornerNames[kCornerCount] = {L"topLeft", L"topRight", L"bottomLeft", L"bottomRight"};

CornerAction CornerActionFromJson(const json::Value* v) {
    if (!v || v->type != json::Value::String) return CornerAction::None;
    for (int i = 0; i < (int)CornerAction::Count; ++i) {
        if (v->str == kCornerActionNames[i]) return (CornerAction)i;
    }
    return CornerAction::None;
}

// "07:30" -> minutes after midnight; `fallback` for anything else.
int MinutesFromJson(const json::Value* v, int fallback) {
    if (!v || v->type != json::Value::String) return fallback;
    const auto& text = v->str;
    const auto first = text.find_first_not_of(L" \t\r\n\v\f");
    if (first == std::wstring::npos) return fallback;
    const auto end = text.find_last_not_of(L" \t\r\n\v\f") + 1;
    const auto colon = text.find(L':', first);
    if (colon == std::wstring::npos || colon == first || colon - first > 2 ||
        end - colon < 2 || end - colon > 3) return fallback;
    int h = 0, m = 0;
    for (size_t i = first; i < end; ++i) {
        if (i == colon) continue;
        if (text[i] < L'0' || text[i] > L'9') return fallback;
        int& part = i < colon ? h : m;
        part = 10 * part + (text[i] - L'0');
    }
    if (h > 23 || m > 59) return fallback;
    return h * 60 + m;
}

json::Value MinutesToJson(int minutes) {
    wchar_t text[8];
    swprintf(text, ARRAYSIZE(text), L"%02d:%02d", minutes / 60, minutes % 60);
    return json::String(text);
}

// settings.json layout version: 2 added the game folders to noInject.
const int kSettingsVersion = 2;

const json::Value* Typed(const json::Value* object, const wchar_t* key, json::Value::Type type) {
    const json::Value* v = object ? object->Get(key) : nullptr;
    return v && v->type == type ? v : nullptr;
}

std::wstring Str(const json::Value* object, const wchar_t* key) {
    const json::Value* v = Typed(object, key, json::Value::String);
    return v ? v->str : std::wstring();
}

// "widgets": what the settings app put on the desktop, and where the host placed it.
widgets::Config LoadWidgets(const json::Value* w) {
    widgets::Config c;
    if (!w || w->type != json::Value::Object) return c;
    c.show = w->GetBool(L"show", c.show);
    c.scale = Clamp(w->GetInt(L"scale", c.scale), widgets::kMinScale, widgets::kMaxScale);
    c.fahrenheit = Str(w, L"units") == L"f";
    c.clockSeconds = w->GetBool(L"clockSeconds", c.clockSeconds);
    c.autoPlace = w->GetBool(L"autoPlace", c.autoPlace);
    // Rows and columns were whole cells before 1.5.0, rows half cells in 1.5.0 ("half"),
    // both since then ("halves").
    const std::wstring grid = Str(w, L"grid");
    const int rowScale = grid == L"half" || grid == L"halves" ? 1 : widgets::kRowSteps;
    const int colScale = grid == L"halves" ? 1 : widgets::kColSteps;
    if (const json::Value* place = Typed(w, L"place", json::Value::Object)) {
        const json::Value* lat = Typed(place, L"latitude", json::Value::Number);
        const json::Value* lon = Typed(place, L"longitude", json::Value::Number);
        c.place.name = Str(place, L"name");
        c.place.valid = lat && lon && !c.place.name.empty() && lat->number >= -90 && lat->number <= 90 &&
                        lon->number >= -180 && lon->number <= 180;
        if (c.place.valid) {
            c.place.latitude = lat->number;
            c.place.longitude = lon->number;
        }
    }
    const json::Value* items = Typed(w, L"items", json::Value::Array);
    for (size_t i = 0; items && i < items->items.size(); ++i) {
        const json::Value& v = items->items[i];
        widgets::Item item;
        item.id = Str(&v, L"id");
        bool duplicate = false;
        for (const widgets::Item& other : c.items) duplicate = duplicate || other.id == item.id;
        if (v.type != json::Value::Object || item.id.empty() || duplicate ||
            !widgets::KindFromName(Str(&v, L"type"), &item.kind)) {
            continue;
        }
        item.size = widgets::SizeFromName(Str(&v, L"size"));
        if (!widgets::Supports(item.kind, item.size)) item.size = widgets::Size::Medium;
        item.look = widgets::LookFromName(Str(&v, L"theme"));
        const json::Value* col = Typed(&v, L"col", json::Value::Number);
        const json::Value* row = Typed(&v, L"row", json::Value::Number);
        item.placed = col && row && col->number >= 0 && row->number >= 0 && col->number < 1000 && row->number < 1000;
        if (item.placed) {
            item.monitor = Str(&v, L"monitor");
            item.col = (int)col->number * colScale;
            item.row = (int)row->number * rowScale;
        }
        item.text = Str(&v, L"text");
        item.path = Str(&v, L"path");
        item.date = Str(&v, L"date");
        c.items.push_back(item);
    }
    return c;
}

// Keys this version doesn't know survive, in the object and in every widget.
json::Value SaveWidgets(const widgets::Config& c, const json::Value* old) {
    json::Value w = old && old->type == json::Value::Object ? *old : json::Object();
    json::Set(&w, L"show", json::Bool(c.show));
    json::Set(&w, L"scale", json::Number(c.scale));
    json::Set(&w, L"units", json::String(c.fahrenheit ? L"f" : L"c"));
    json::Set(&w, L"clockSeconds", json::Bool(c.clockSeconds));
    json::Set(&w, L"autoPlace", json::Bool(c.autoPlace));
    json::Set(&w, L"grid", json::String(L"halves"));
    if (c.place.valid) {
        const json::Value* oldPlace = Typed(&w, L"place", json::Value::Object);
        json::Value place = oldPlace ? *oldPlace : json::Object();
        json::Set(&place, L"name", json::String(c.place.name));
        json::Set(&place, L"latitude", json::Number(c.place.latitude));
        json::Set(&place, L"longitude", json::Number(c.place.longitude));
        json::Set(&w, L"place", place);
    }
    const json::Value* oldItems = Typed(&w, L"items", json::Value::Array);
    json::Value items;
    items.type = json::Value::Array;
    for (const widgets::Item& item : c.items) {
        json::Value v = json::Object();
        for (size_t i = 0; oldItems && i < oldItems->items.size(); ++i) {
            if (oldItems->items[i].type == json::Value::Object && Str(&oldItems->items[i], L"id") == item.id) {
                v = oldItems->items[i];
            }
        }
        json::Set(&v, L"id", json::String(item.id));
        json::Set(&v, L"type", json::String(widgets::KindName(item.kind)));
        json::Set(&v, L"size", json::String(widgets::SizeName(item.size)));
        json::Set(&v, L"theme", json::String(widgets::LookName(item.look)));
        if (item.placed) {
            json::Set(&v, L"monitor", json::String(item.monitor));
            json::Set(&v, L"col", json::Number(item.col));
            json::Set(&v, L"row", json::Number(item.row));
        }
        if (item.kind == widgets::Kind::Notes || item.kind == widgets::Kind::Countdown) {
            json::Set(&v, L"text", json::String(item.text));
        }
        if (item.kind == widgets::Kind::Photo) json::Set(&v, L"path", json::String(item.path));
        if (item.kind == widgets::Kind::Countdown) json::Set(&v, L"date", json::String(item.date));
        items.items.push_back(v);
    }
    json::Set(&w, L"items", items);
    return w;
}

bool Same(const json::Value* a, const json::Value* b) {
    return a == b || (a && b && *a == *b);
}

// The host can move, resize and remove existing widgets. Always match by id,
// never by array index. A concurrent deletion must not resurrect a stale item.
bool MergeFields(const json::Value& before, const json::Value& edited, const json::Value& original,
                 json::Value* disk);

bool MergeItems(const json::Value& before, const json::Value& edited, const json::Value* original,
                json::Value* disk) {
    if (disk->type != json::Value::Array || !original || original->type != json::Value::Array) return false;
    auto find = [](auto& list, const std::wstring& id) {
        return std::find_if(list.begin(), list.end(), [&](const auto& v) { return Str(&v, L"id") == id; });
    };
    for (const auto& item : before.items) {
        const auto id = Str(&item, L"id");
        auto edit = find(edited.items, id);
        if (edit != edited.items.end() && *edit == item) continue;
        auto current = find(disk->items, id);
        auto old = find(original->items, id);
        if (old == original->items.end()) return false;
        if (edit == edited.items.end()) {
            if (current == disk->items.end()) continue;
            if (*current != *old) return false;
            disk->items.erase(current);
        } else if (current == disk->items.end() || !MergeFields(item, *edit, *old, &*current)) return false;
    }
    for (const auto& item : edited.items) {
        const auto id = Str(&item, L"id");
        if (find(before.items, id) != before.items.end()) continue;
        if (find(disk->items, id) != disk->items.end()) return false;
        disk->items.push_back(item);
    }
    return true;
}

// Compare the two projections to detect user edits, and the two raw documents
// to distinguish concurrent changes from omitted defaults and unknown fields.
bool MergeFields(const json::Value& before, const json::Value& edited, const json::Value& original,
                 json::Value* disk) {
    for (const auto& [key, value] : edited.members) {
        const auto* base = before.Get(key.c_str());
        if (Same(base, &value)) continue;
        const auto* old = original.Get(key.c_str());
        const auto* current = disk->Get(key.c_str());
        if (Same(current, &value)) continue;
        if (base && value.type == json::Value::Object && base->type == json::Value::Object) {
            if (current && current->type != json::Value::Object) return false;
            if (old && !current) return false;
            auto merged = current ? *current : json::Object();
            if (!MergeFields(*base, value, old ? *old : json::Object(), &merged)) return false;
            json::Set(disk, key.c_str(), std::move(merged));
        } else if (key == L"items" && base && value.type == json::Value::Array && current && old) {
            auto merged = *current;
            if (!MergeItems(*base, value, old, &merged)) return false;
            json::Set(disk, key.c_str(), std::move(merged));
        } else {
            if (!Same(old, current)) return false;
            json::Set(disk, key.c_str(), value);
        }
    }
    return true;
}

}  // namespace

std::vector<std::wstring> DefaultNoInject() {
    return {L"robloxplayerbeta.exe", L"valorant-win64-shipping.exe", L"fortniteclient-win64-shipping.exe",
            L"r5apex.exe", L"r5apex_dx12.exe", L"cs2.exe", L"overwatch.exe", L"cod.exe", L"wow.exe",
            L"\\steamapps\\common\\", L"\\epic games\\", L"\\riot games\\", L"\\xboxgames\\",
            L"\\ea games\\", L"\\ubisoft game launcher\\games\\", L"\\gog galaxy\\games\\"};
}

void SettingsStore::InitPath() {
    path_ = RoamingDataDir() + L"\\settings.json";
}

SettingsStore::UpdateChoice SettingsStore::ReadUpdateChoice() const {
    if (path_.empty()) return UpdateChoice::Unknown;
    json::Value root;
    const auto status = ReadDocument(path_, &root);
    if (status == ReadStatus::Missing) return UpdateChoice::Automatic;
    if (status != ReadStatus::Ok) return UpdateChoice::Unknown;
    const auto* updates = root.Get(L"updates");
    if (!updates) return UpdateChoice::Automatic;
    if (updates->type != json::Value::Object) return UpdateChoice::Unknown;
    for (auto key : {L"check", L"autoInstall"}) {
        const auto* value = updates->Get(key);
        if (value && value->type != json::Value::Bool) return UpdateChoice::Unknown;
    }
    if (!updates->GetBool(L"check", true)) return UpdateChoice::Disabled;
    return updates->GetBool(L"autoInstall", true) ? UpdateChoice::Automatic : UpdateChoice::Manual;
}

bool SettingsStore::Create(uint32_t hostInstance, SECURITY_ATTRIBUTES* sa) {
    instance_ = hostInstance;
    InitPath();
    // Read-only for the DLLs; may already exist if a previous host died while
    // programs still had it mapped - then it is simply reused.
    // Access denied = the section of a previous (elevated) host is still held by DLLs
    // that are shutting down; they let go of it within moments.
    for (int attempt = 0; attempt < 30; ++attempt) {
        map_ = CreateFileMappingW(INVALID_HANDLE_VALUE, sa, PAGE_READWRITE, 0, sizeof(SharedSettings),
                                  MACWIN_SETTINGS_SECTION);
        if (map_ || GetLastError() != ERROR_ACCESS_DENIED) break;
        Sleep(100);
    }
    if (!map_) {
        Log(L"CreateFileMapping(settings) failed: %lu", GetLastError());
        return false;
    }
    view_ = (SharedSettings*)MapViewOfFile(map_, FILE_MAP_WRITE, 0, 0, sizeof(SharedSettings));
    if (!view_) {
        Log(L"MapViewOfFile(settings) failed: %lu", GetLastError());
        return false;
    }
    return true;
}

void SettingsStore::SetIpcWindow(HWND hwnd) {
    ipcHwnd_ = (uint64_t)(uintptr_t)hwnd;
}

bool SettingsStore::Load() {
    HostSettings d;   // defaults
    json::Value root;
    ReadStatus status = ReadDocument(path_, &root);
    if (status == ReadStatus::Missing && root_.type != json::Value::Object) {
        s_ = d;
        // A new install: the settings window greets the user once (and removes this).
        root_ = json::Object();
        json::Set(&root_, L"welcome", json::Bool(true));
        if (SaveDocument(true)) {
            loaded_ = true;
            return true;
        }
        root_ = {};
        root = {};
        status = ReadDocument(path_, &root);   // a concurrent first launch may have won
    }
    if (status != ReadStatus::Ok) {
        loaded_ = false;
        Log(L"settings: reload refused (%ls), file left untouched",
            status == ReadStatus::TooLarge ? L"too large" : status == ReadStatus::Invalid ? L"invalid document"
            : status == ReadStatus::Missing ? L"file disappeared" : L"read failed");
        return false;
    }
    // An older file: new default protections are added to what the user has.
    bool migrate = root.GetInt(L"settingsVersion", 1) < kSettingsVersion;
    auto protections = root.GetStrings(L"noInject", d.noInject);
    if (migrate) {
        for (const std::wstring& entry : DefaultNoInject()) {
            bool present = false;
            for (const std::wstring& have : protections) present = present || _wcsicmp(have.c_str(), entry.c_str()) == 0;
            if (!present) protections.push_back(entry);
        }
        if (!ProgramListFits(protections)) {
            Log(L"settings: not enough space for all protections during migration");
            loaded_ = false;
            return false;
        }
    }
    loaded_ = true;
    Decode(root);
    if (migrate) {
        s_.noInject = std::move(protections);
        if (SaveDocument(false)) Log(L"settings: updated to version %d", kSettingsVersion);
        else {
            baseline_ = s_;
            loaded_ = false;
            Log(L"settings: migration not saved, keeping protections in memory");
        }
    }
    return true;
}

void SettingsStore::Decode(const json::Value& root) {
    HostSettings d;
    s_ = d;
    root_ = root;
    s_.enabled = root.GetBool(L"enabled", d.enabled);
    s_.devMode = root.GetBool(L"devMode", d.devMode);
    s_.devAllowlist = root.GetStrings(L"devAllowlist", d.devAllowlist);
    s_.noInject = root.GetStrings(L"noInject", d.noInject);
    const json::Value* language = root.Get(L"language");
    s_.language = language && language->type == json::Value::String ? language->str : d.language;
    if (const json::Value* u = root.Get(L"updates"); u && u->type == json::Value::Object) {
        s_.updateCheck = u->GetBool(L"check", d.updateCheck);
        s_.updateAutoInstall = u->GetBool(L"autoInstall", d.updateAutoInstall);
    }
    const json::Value* g = root.Get(L"genie");
    json::Value empty;
    empty.type = json::Value::Object;
    if (!g || g->type != json::Value::Object) g = &empty;
    s_.genie.style = StyleFromJson(g->Get(L"style"), d.genie.style);
    s_.genie.durationMs = Clamp(g->GetInt(L"durationMs", d.genie.durationMs), 50, 2000);
    s_.genie.restore = g->GetBool(L"restoreAnimation", d.genie.restore);
    s_.genie.switchAnimations = g->GetBool(L"switchAnimations", d.genie.switchAnimations);
    s_.genie.openEffect = EffectFromJson(g->Get(L"openAnimation"), d.genie.openEffect);
    s_.genie.closeEffect = EffectFromJson(g->Get(L"closeAnimation"), d.genie.closeEffect);
    s_.genie.openDurationMs = Clamp(g->GetInt(L"openDurationMs", d.genie.openDurationMs), 100, 1500);
    s_.genie.closeDurationMs = Clamp(g->GetInt(L"closeDurationMs", d.genie.closeDurationMs), 100, 1500);
    s_.genie.multiMonitor = g->GetBool(L"multiMonitor", d.genie.multiMonitor);
    s_.genie.followSystemMotion = g->GetBool(L"followSystemMotion", d.genie.followSystemMotion);
    s_.genie.followEnergySaver = g->GetBool(L"followEnergySaver", d.genie.followEnergySaver);
    s_.genie.unhideTaskbar = g->GetBool(L"unhideTaskbar", d.genie.unhideTaskbar);
    s_.genie.unhideDurationMs = Clamp(g->GetInt(L"unhideDurationMs", d.genie.unhideDurationMs), 0, 5000);
    s_.genie.meshQuality = Clamp(g->GetInt(L"meshQuality", d.genie.meshQuality), 8, 96);
    s_.genie.cornerRadius = Clamp(g->GetInt(L"cornerRadius", d.genie.cornerRadius), 0, 40);
    s_.genie.cornerSmoothing = Clamp(g->GetInt(L"cornerSmoothing", d.genie.cornerSmoothing), 0, 100);
    s_.genie.windowBorders = g->GetBool(L"windowBorders", d.genie.windowBorders);
    const json::Value* icons = Typed(&root, L"appIcons", json::Value::Object);
    s_.appIcons = icons ? icons->GetBool(L"enabled", d.appIcons) : d.appIcons;
    if (icons && icons->Get(L"apps")) s_.iconAssignments = *icons->Get(L"apps");
    s_.genie.excluded = g->GetStrings(L"excludedPrograms", d.genie.excluded);
    s_.widgets = LoadWidgets(root.Get(L"widgets"));
    s_.desktop = d.desktop;
    if (const json::Value* desk = Typed(&root, L"desktop", json::Value::Object)) {
        const json::Value* corners = Typed(desk, L"hotCorners", json::Value::Object);
        for (int i = 0; corners && i < kCornerCount; ++i) s_.desktop.corners[i] = CornerActionFromJson(corners->Get(kCornerNames[i]));
        s_.desktop.overviewHotkey = desk->GetBool(L"overviewHotkey", d.desktop.overviewHotkey);
    }
    s_.appearance = d.appearance;
    if (const json::Value* a = Typed(&root, L"appearance", json::Value::Object)) {
        s_.appearance.darkMode = a->GetBool(L"darkMode", d.appearance.darkMode);
        s_.appearance.wallpaper = a->GetBool(L"wallpaper", d.appearance.wallpaper);
        s_.appearance.dayWallpaper = Str(a, L"dayWallpaper");
        s_.appearance.nightWallpaper = Str(a, L"nightWallpaper");
        s_.appearance.followSun = Str(a, L"schedule") != L"times";
        s_.appearance.dayStartMinutes = MinutesFromJson(a->Get(L"dayStart"), d.appearance.dayStartMinutes);
        s_.appearance.nightStartMinutes = MinutesFromJson(a->Get(L"nightStart"), d.appearance.nightStartMinutes);
    }
    s_.island = d.island;
    if (const json::Value* is = Typed(&root, L"island", json::Value::Object)) {
        island::Config& i = s_.island;
        i.enabled = is->GetBool(L"enabled", d.island.enabled);
        i.music = is->GetBool(L"music", d.island.music);
        i.youtube = is->GetBool(L"youtube", d.island.youtube);
        i.calls = is->GetBool(L"calls", d.island.calls);
        i.mirroring = is->GetBool(L"mirroring", d.island.mirroring);
        i.charging = is->GetBool(L"charging", d.island.charging);
        i.lowBattery = is->GetBool(L"lowBattery", d.island.lowBattery);
        i.airplane = is->GetBool(L"airplane", d.island.airplane);
        i.mobileData = is->GetBool(L"mobileData", d.island.mobileData);
        i.silent = is->GetBool(L"silent", d.island.silent);
        i.output = is->GetBool(L"output", d.island.output);
        i.hoverExpand = is->GetBool(L"hoverExpand", d.island.hoverExpand);
        i.followActive = Str(is, L"monitor") == L"active";
    }
    baseline_ = s_;
}

bool SettingsStore::Save() {
    if (loaded_ && SaveDocument(false)) return true;
    s_ = baseline_;
    Log(L"settings: write refused, reverting the local edit");
    return false;
}

json::Value SettingsStore::Encode(const HostSettings& s) const {
    json::Value root = root_.type == json::Value::Object ? root_ : json::Object();
    json::Set(&root, L"settingsVersion", json::Number(kSettingsVersion));
    json::Set(&root, L"enabled", json::Bool(s.enabled));
    json::Set(&root, L"devMode", json::Bool(s.devMode));
    json::Set(&root, L"devAllowlist", json::Strings(s.devAllowlist));
    json::Set(&root, L"noInject", json::Strings(s.noInject));
    json::Set(&root, L"language", json::String(s.language));
    const json::Value* oldUpdates = root.Get(L"updates");
    json::Value updates = oldUpdates && oldUpdates->type == json::Value::Object ? *oldUpdates : json::Object();
    json::Set(&updates, L"check", json::Bool(s.updateCheck));
    json::Set(&updates, L"autoInstall", json::Bool(s.updateAutoInstall));
    json::Set(&root, L"updates", updates);
    const json::Value* oldGenie = root.Get(L"genie");
    json::Value g = oldGenie && oldGenie->type == json::Value::Object ? *oldGenie : json::Object();
    json::Set(&g, L"style", json::String(kStyleNames[s.genie.style]));
    json::Set(&g, L"durationMs", json::Number(s.genie.durationMs));
    json::Set(&g, L"restoreAnimation", json::Bool(s.genie.restore));
    json::Set(&g, L"switchAnimations", json::Bool(s.genie.switchAnimations));
    json::Set(&g, L"openAnimation", json::String(kEffectNames[s.genie.openEffect]));
    json::Set(&g, L"closeAnimation", json::String(kEffectNames[s.genie.closeEffect]));
    json::Set(&g, L"openDurationMs", json::Number(s.genie.openDurationMs));
    json::Set(&g, L"closeDurationMs", json::Number(s.genie.closeDurationMs));
    json::Set(&g, L"multiMonitor", json::Bool(s.genie.multiMonitor));
    json::Set(&g, L"followSystemMotion", json::Bool(s.genie.followSystemMotion));
    json::Set(&g, L"followEnergySaver", json::Bool(s.genie.followEnergySaver));
    json::Set(&g, L"unhideTaskbar", json::Bool(s.genie.unhideTaskbar));
    json::Set(&g, L"unhideDurationMs", json::Number(s.genie.unhideDurationMs));
    json::Set(&g, L"meshQuality", json::Number(s.genie.meshQuality));
    json::Set(&g, L"cornerRadius", json::Number(s.genie.cornerRadius));
    json::Set(&g, L"cornerSmoothing", json::Number(s.genie.cornerSmoothing));
    json::Set(&g, L"windowBorders", json::Bool(s.genie.windowBorders));
    json::Set(&g, L"excludedPrograms", json::Strings(s.genie.excluded));
    json::Set(&root, L"genie", g);
    const json::Value* oldIcons = root.Get(L"appIcons");
    json::Value icons = oldIcons && oldIcons->type == json::Value::Object ? *oldIcons : json::Object();
    json::Set(&icons, L"enabled", json::Bool(s.appIcons));
    json::Set(&root, L"appIcons", icons);
    json::Set(&root, L"widgets", SaveWidgets(s.widgets, root.Get(L"widgets")));
    const json::Value* oldDesktop = Typed(&root, L"desktop", json::Value::Object);
    json::Value desk = oldDesktop ? *oldDesktop : json::Object();
    json::Value corners = json::Object();
    for (int i = 0; i < kCornerCount; ++i) {
        json::Set(&corners, kCornerNames[i], json::String(kCornerActionNames[(int)s.desktop.corners[i]]));
    }
    json::Set(&desk, L"hotCorners", corners);
    json::Set(&desk, L"overviewHotkey", json::Bool(s.desktop.overviewHotkey));
    json::Set(&root, L"desktop", desk);
    const json::Value* oldAppearance = Typed(&root, L"appearance", json::Value::Object);
    json::Value a = oldAppearance ? *oldAppearance : json::Object();
    json::Set(&a, L"darkMode", json::Bool(s.appearance.darkMode));
    json::Set(&a, L"wallpaper", json::Bool(s.appearance.wallpaper));
    json::Set(&a, L"dayWallpaper", json::String(s.appearance.dayWallpaper));
    json::Set(&a, L"nightWallpaper", json::String(s.appearance.nightWallpaper));
    json::Set(&a, L"schedule", json::String(s.appearance.followSun ? L"sun" : L"times"));
    json::Set(&a, L"dayStart", MinutesToJson(s.appearance.dayStartMinutes));
    json::Set(&a, L"nightStart", MinutesToJson(s.appearance.nightStartMinutes));
    json::Set(&root, L"appearance", a);
    const json::Value* oldIsland = Typed(&root, L"island", json::Value::Object);
    json::Value is = oldIsland ? *oldIsland : json::Object();
    json::Set(&is, L"enabled", json::Bool(s.island.enabled));
    json::Set(&is, L"music", json::Bool(s.island.music));
    json::Set(&is, L"youtube", json::Bool(s.island.youtube));
    json::Set(&is, L"calls", json::Bool(s.island.calls));
    json::Set(&is, L"mirroring", json::Bool(s.island.mirroring));
    json::Set(&is, L"charging", json::Bool(s.island.charging));
    json::Set(&is, L"lowBattery", json::Bool(s.island.lowBattery));
    json::Set(&is, L"airplane", json::Bool(s.island.airplane));
    json::Set(&is, L"mobileData", json::Bool(s.island.mobileData));
    json::Set(&is, L"silent", json::Bool(s.island.silent));
    json::Set(&is, L"output", json::Bool(s.island.output));
    json::Set(&is, L"hoverExpand", json::Bool(s.island.hoverExpand));
    json::Set(&is, L"monitor", json::String(s.island.followActive ? L"active" : L"main"));
    json::Set(&root, L"island", is);
    return root;
}

bool SettingsStore::SaveDocument(bool create) {
    if (!ValidLists(s_)) return false;
    SettingsWriteLock lock(path_);
    if (!lock.Acquired()) return false;
    json::Value root = Encode(s_);
    if (!create) {
        json::Value disk;
        if (ReadDocument(path_, &disk) != ReadStatus::Ok) return false;
        auto before = Encode(baseline_);
        // Grid units and their coordinates must change together for pre-1.6 profiles.
        if (const auto* old = Typed(&root_, L"widgets", json::Value::Object); old && Str(old, L"grid") != L"halves") {
            if (!Same(old, disk.Get(L"widgets"))) return false;
            json::Set(&before, L"widgets", *old);
        }
        if (!MergeFields(before, root, root_, &disk)) return false;
        if (disk.GetInt(L"settingsVersion", 1) < kSettingsVersion) {
            json::Set(&disk, L"settingsVersion", json::Number(kSettingsVersion));
        }
        root = std::move(disk);
    }
    std::wstring t = json::Serialize(root) + L"\n";

    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, t.c_str(), (int)t.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0 || (DWORD)n > kMaxSettingsBytes) return false;
    std::string bytes((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, t.c_str(), (int)t.size(), &bytes[0], n, nullptr, nullptr);

    // Write to a temp file and swap it in, so a crash never leaves half a file. Its name is
    // this process's own: the settings app swaps in a file of its own at the same time.
    std::wstring tmp = path_ + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(h, bytes.data(), (DWORD)bytes.size(), &written, nullptr) && written == bytes.size();
    CloseHandle(h);
#ifdef MACWIN_SETTINGS_TEST
    // Let the test process stop exactly between writing the private file and publishing it.
    extern bool SettingsTestBeforeReplace();
    if (ok) ok = SettingsTestBeforeReplace();
#endif
    ok = ok && MoveFileExW(tmp.c_str(), path_.c_str(), MOVEFILE_WRITE_THROUGH | (create ? 0 : MOVEFILE_REPLACE_EXISTING));
    if (ok) Decode(root);
    if (!ok) {
        Log(L"settings: saving %ls failed: %lu", path_.c_str(), GetLastError());
        DeleteFileW(tmp.c_str());
    }
    return ok;
}

bool SettingsStore::AllowsActivation(DWORD pid) const {
    if (!SwitchingEnabled() || !view_ || !pid) return false;
    // The DLL advertises readiness only after its existing process protections
    // have accepted the process. Do not query or attach to other applications.
    wchar_t name[96];
    swprintf(name, 96, MACWIN_ACTIVE_FMT, instance_, pid);
    HANDLE active = OpenEventW(SYNCHRONIZE, FALSE, name);
    if (!active) {
        swprintf(name, 96, MACWIN_ACTIVE32_FMT, instance_, pid);
        active = OpenEventW(SYNCHRONIZE, FALSE, name);
    }
    if (!active) return false;
    CloseHandle(active);
    mw::ImageNames image;
    if (!mw::ProcessImageNames(pid, &image)) return false;
    if (wcscmp(image.base, MACWIN_SETTINGS_EXE) == 0) return true;
    return !mw::ListMatches(view_->noInject, image) && !mw::ListMatches(view_->genieExcluded, image) &&
           (!s_.devMode || mw::ListMatches(view_->devAllowlist, image));
}

void SettingsStore::Write(bool enabled) {
    if (!view_) return;
    if (!ValidLists(s_)) {
        Log(L"settings: refusing to publish an incomplete list");
        return;
    }
    SharedSettings* v = view_;
    InterlockedIncrement(&v->seq);   // odd: readers retry
    MemoryBarrier();
    v->magic = MACWIN_SETTINGS_MAGIC;
    v->size = sizeof(SharedSettings);
    v->hostPid = GetCurrentProcessId();
    v->hostInstance = instance_;
    v->hostIpcHwnd = ipcHwnd_;
    v->enabled = enabled ? 1 : 0;
    v->devMode = s_.devMode ? 1 : 0;
    v->genieDurationMs = s_.genie.durationMs;
    v->genieRestore = s_.genie.restore ? 1 : 0;
    v->genieLaunch = s_.genie.openEffect != MW_EFFECT_SYSTEM ? 1 : 0;
    v->openEffect = s_.genie.openEffect;
    v->closeEffect = s_.genie.closeEffect;
    v->openDurationMs = s_.genie.openDurationMs;
    v->closeDurationMs = s_.genie.closeDurationMs;
    v->genieMultiMonitor = s_.genie.multiMonitor ? 1 : 0;
    v->genieUnhideTaskbar = s_.genie.unhideTaskbar ? 1 : 0;
    v->genieUnhideDurationMs = s_.genie.unhideDurationMs;
    v->genieMeshQuality = s_.genie.meshQuality;
    v->cornerRadius = s_.genie.cornerRadius;
    v->cornerSmoothing = s_.genie.cornerSmoothing;
    // Let DWM draw its own 8 px circle. For other shapes the DLL checks each window
    // before replacing its frame, keeping native rounding wherever a cut would hurt it.
    v->windowCorners = 1;
    v->smoothCorners = v->cornerSmoothing == 0 && v->cornerRadius == 8;
    v->hideBorders = s_.genie.windowBorders ? 0 : 1;
    v->appIcons = s_.appIcons ? 1 : 0;
    v->reduceMotion = ReduceMotion() ? 1 : 0;
    WriteList(v->genieExcluded, s_.genie.excluded);
    WriteList(v->noInject, s_.noInject);
    WriteList(v->devAllowlist, s_.devAllowlist);
    v->generation = v->generation + 1;
    MemoryBarrier();
    InterlockedIncrement(&v->seq);   // even again
}

void SettingsStore::Publish() {
    Write(s_.enabled);
}

void SettingsStore::PublishDisabled() {
    Write(false);
}
