// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>
#include <string>

// Own only the two test programs launched on the hosted Windows desktop.
struct Client {
    HWND hwnd = nullptr;
    HANDLE process = nullptr;
    DWORD pid = 0;
    Client() = default;
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    bool Start(const wchar_t* exe) {
        std::wstring command = L"\"" + std::wstring(exe) + L"\" --switch-test";
        STARTUPINFOW info = {sizeof(info)};
        PROCESS_INFORMATION pi = {};
        if (!CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &info, &pi)) return false;
        process = pi.hProcess;
        pid = pi.dwProcessId;
        CloseHandle(pi.hThread);
        if (WaitForInputIdle(process, 10000) != 0) return false;
        EnumWindows([](HWND window, LPARAM data) -> BOOL {
            auto& client = *reinterpret_cast<Client*>(data);
            DWORD owner = 0;
            wchar_t name[64] = {};
            if (GetWindowThreadProcessId(window, &owner) && owner == client.pid &&
                GetClassNameW(window, name, ARRAYSIZE(name)) && wcscmp(name, L"MacWinTestWindow") == 0) {
                client.hwnd = window;
                return FALSE;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(this));
        return Visible();
    }

    bool Visible() const {
        DWORD owner = 0;
        return hwnd && GetWindowThreadProcessId(hwnd, &owner) && owner == pid && IsWindowVisible(hwnd) &&
               !IsIconic(hwnd) && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    }

    ~Client() {
        if (!process) return;
        DWORD owner = 0;
        if (hwnd && GetWindowThreadProcessId(hwnd, &owner) && owner == pid) PostMessageW(hwnd, WM_CLOSE, 0, 0);
        if (WaitForSingleObject(process, 3000) == WAIT_TIMEOUT) TerminateProcess(process, 1);
        CloseHandle(process);
    }
};
