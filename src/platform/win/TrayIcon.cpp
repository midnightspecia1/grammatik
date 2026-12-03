#include "platform/win/TrayIcon.h"

#include <cwchar>

namespace gk::win {

TrayIcon::~TrayIcon() { destroy(); }

bool TrayIcon::create(HWND owner, UINT callbackMsg, HICON icon, const std::wstring& tip) {
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = owner;
    nid_.uID = 1;
    nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    nid_.uCallbackMessage = callbackMsg;
    nid_.hIcon = icon;
    wcsncpy_s(nid_.szTip, tip.c_str(), _TRUNCATE);
    created_ = Shell_NotifyIconW(NIM_ADD, &nid_) != 0;
    if (created_) {
        nid_.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid_);
    }
    return created_;
}

void TrayIcon::setTip(const std::wstring& tip) {
    if (!created_) return;
    nid_.uFlags = NIF_TIP | NIF_SHOWTIP;
    wcsncpy_s(nid_.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void TrayIcon::balloon(const std::wstring& title, const std::wstring& text, bool error) {
    if (!created_) return;
    nid_.uFlags = NIF_INFO;
    wcsncpy_s(nid_.szInfoTitle, title.c_str(), _TRUNCATE);
    wcsncpy_s(nid_.szInfo, text.c_str(), _TRUNCATE);
    nid_.dwInfoFlags = error ? NIIF_ERROR : NIIF_INFO;
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void TrayIcon::destroy() {
    if (!created_) return;
    Shell_NotifyIconW(NIM_DELETE, &nid_);
    created_ = false;
}

} // namespace gk::win
