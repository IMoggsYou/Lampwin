// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#include <filesystem>
#include <iostream>
#include <string>
#include "host/settings_store.h"

namespace {
bool pauseBeforeReplace = false;
}

bool SettingsTestBeforeReplace() {
    if (!pauseBeforeReplace) return true;
    std::cout << "staged" << std::endl;
    std::string command;
    return std::getline(std::cin, command) && command == "publish";
}

// The parent supplies a random directory name, never a path to a user's settings.
int RunSettingsWriter(const wchar_t* token) {
    namespace fs = std::filesystem;
    if (wcslen(token) != 32 || wcsspn(token, L"0123456789abcdef") != 32) return 2;
    const auto path = fs::temp_directory_path() / (std::wstring(L"MacWinWriters-") + token) / L"fixture.json";
    if (!fs::is_regular_file(path)) return 3;
    SettingsStore store(path.wstring());
    std::string command;
    while (std::getline(std::cin, command)) {
        if (command == "quit") return 0;
        if (command == "load") {
            if (!store.Load() || store.Get().widgets.items.size() != 1) return 4;
            std::cout << "loaded" << std::endl;
            continue;
        }
        if (store.Get().widgets.items.size() != 1) return 5;
        auto& current = store.Get();
        if (command == "conflict") {
            current.widgets.items[0].text = L"host";
        } else if (command == "save" || command == "stage") {
            current.enabled = !current.enabled;
            current.widgets.items[0].row ^= 1;
        } else return 6;
        pauseBeforeReplace = command == "stage";
        const bool ok = store.Save();
        pauseBeforeReplace = false;
        std::cout << (ok ? "saved" : "refused") << std::endl;
    }
    return 7;
}
