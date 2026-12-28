// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>
#include <winhttp.h>
#include <memory>
#include <new>

// One outstanding operation per request. The worker alone calls WinHTTP and
// closes the request. Callbacks can outlive that close, so they own their event
// and read buffer until HANDLE_CLOSING. No callback references the host.
class UpdateTransfer {
public:
    UpdateTransfer() = default;
    UpdateTransfer(const UpdateTransfer&) = delete;
    UpdateTransfer& operator=(const UpdateTransfer&) = delete;
    ~UpdateTransfer() {
        if (completed_) CloseHandle(completed_);
    }

    static UpdateTransfer* Attach(HINTERNET request) {
        std::unique_ptr<UpdateTransfer> transfer(new (std::nothrow) UpdateTransfer);
        if (!transfer || !transfer->completed_) return nullptr;
        DWORD_PTR context = reinterpret_cast<DWORD_PTR>(transfer.get());
        if (!WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context))) return nullptr;
        constexpr DWORD flags = WINHTTP_CALLBACK_FLAG_HANDLES | WINHTTP_CALLBACK_FLAG_SENDREQUEST_COMPLETE |
                                WINHTTP_CALLBACK_FLAG_HEADERS_AVAILABLE | WINHTTP_CALLBACK_FLAG_READ_COMPLETE |
                                WINHTTP_CALLBACK_FLAG_REQUEST_ERROR;
        if (WinHttpSetStatusCallback(request, Callback, flags, 0) == WINHTTP_INVALID_STATUS_CALLBACK) return nullptr;
        return transfer.release();
    }

    static void CALLBACK Callback(HINTERNET, DWORD_PTR context, DWORD status, void* data, DWORD size) {
        auto* transfer = reinterpret_cast<UpdateTransfer*>(context);
        if (!transfer) return;
        if (status == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) {
            delete transfer;
            return;
        }
        if (status == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR) {
            transfer->error_ = data && size >= sizeof(WINHTTP_ASYNC_RESULT)
                                   ? static_cast<WINHTTP_ASYNC_RESULT*>(data)->dwError : ERROR_INVALID_DATA;
        } else if (status == WINHTTP_CALLBACK_STATUS_READ_COMPLETE) {
            transfer->bytes = size;
        } else if (status != WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE &&
                   status != WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE) {
            return;
        }
        transfer->status_ = status;
        SetEvent(transfer->completed_);
    }

    bool Wait(HANDLE cancel, DWORD expected) const {
        HANDLE events[] = {cancel, completed_};
        DWORD result = WaitForMultipleObjects(2, events, FALSE, INFINITE);
        if (result == WAIT_OBJECT_0 + 1 && status_ == expected) return true;
        if (result == WAIT_OBJECT_0) SetLastError(ERROR_OPERATION_ABORTED);
        else if (result != WAIT_FAILED) SetLastError(error_ ? error_ : ERROR_INVALID_DATA);
        return false;
    }

    char buffer[64 * 1024];
    DWORD bytes = 0;

private:
    HANDLE completed_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    DWORD status_ = 0, error_ = 0;
};
