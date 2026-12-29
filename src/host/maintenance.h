// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>
#include <string>

namespace maintenance {

// An unknown account must not grant an elevated uninstaller access to profile
// cleanup. Looking up the current account twice would hide a failed WTS query.
inline bool SameProfile(const std::wstring& current, const std::wstring& interactive) {
    return !interactive.empty() && current == interactive;
}

inline bool MatchesImage(const std::wstring& directory, const std::wstring& image, const wchar_t* name) {
    if (directory.empty() || image.empty()) return false;
    std::wstring expected = directory;
    if (expected.back() != L'\\') expected += L'\\';
    expected += name;
    return CompareStringOrdinal(expected.c_str(), -1, image.c_str(), -1, TRUE) == CSTR_EQUAL;
}

}  // namespace maintenance
