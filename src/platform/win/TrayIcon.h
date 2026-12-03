#pragma once
#include <windows.h>
#include <shellapi.h>

#include <string>

namespace gk::win {

class TrayIcon {
public:
    ~TrayIcon();
    bool create(HWND owner, UINT callbackMsg, HICON icon, const std::wstring& tip);
    void setTip(const std::wstring& tip);
    void balloon(const std::wstring& title, const std::wstring& text, bool error = false);
    void destroy();

private:
    NOTIFYICONDATAW nid_{};
    bool created_ = false;
};

} // namespace gk::win
