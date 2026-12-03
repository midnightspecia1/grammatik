#include "platform/win/WinUtil.h"

#include <shellscalingapi.h>
#include <shlobj.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>

#pragma comment(lib, "shcore.lib")

namespace gk::win {

std::wstring utf8ToW(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string wToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring exeDir() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    std::wstring p(buf, n);
    auto slash = p.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : p.substr(0, slash);
}

std::wstring appDataDir() {
    PWSTR path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &path))) {
        out = std::wstring(path) + L"\\Grammatik";
        CoTaskMemFree(path);
    } else {
        out = exeDir();
    }
    CreateDirectoryW(out.c_str(), nullptr);
    return out;
}

std::wstring processNameForPid(DWORD pid) {
    std::wstring name;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return name;
    wchar_t buf[MAX_PATH * 2];
    DWORD size = (DWORD)std::size(buf);
    if (QueryFullProcessImageNameW(h, 0, buf, &size)) {
        std::wstring p(buf, size);
        auto slash = p.find_last_of(L"\\/");
        name = slash == std::wstring::npos ? p : p.substr(slash + 1);
        for (auto& c : name) c = (wchar_t)towlower(c);
    }
    CloseHandle(h);
    return name;
}

namespace {
std::mutex g_logMu;
FILE* g_logFile = nullptr;
}

void logInit(bool toFile) {
    std::lock_guard<std::mutex> lk(g_logMu);
    if (toFile && !g_logFile) {
        std::wstring p = appDataDir() + L"\\grammatik.log";
        g_logFile = _wfopen(p.c_str(), L"w");
    }
}

void log(const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    SYSTEMTIME st;
    GetLocalTime(&st);
    char line[2200];
    snprintf(line, sizeof(line), "%02d:%02d:%02d.%03d %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, buf);
    OutputDebugStringA(line);
    std::lock_guard<std::mutex> lk(g_logMu);
    if (g_logFile) {
        fputs(line, g_logFile);
        fflush(g_logFile);
    }
}

float dpiScaleAt(POINT pt) {
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    UINT dx = 96, dy = 96;
    if (FAILED(GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy))) return 1.0f;
    return dx / 96.0f;
}

} // namespace gk::win
