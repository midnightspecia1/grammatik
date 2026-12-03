#pragma once
#include <windows.h>

#include <string>

namespace gk::win {

// On Windows wchar_t is UTF-16, so these are cheap copies.
inline std::u16string toU16(const std::wstring& s) { return std::u16string(s.begin(), s.end()); }
inline std::u16string toU16(const wchar_t* s, size_t n) { return std::u16string(s, s + n); }
inline std::wstring toW(const std::u16string& s) { return std::wstring(s.begin(), s.end()); }
std::wstring utf8ToW(const std::string& s);
std::string wToUtf8(const std::wstring& s);

std::wstring exeDir();
std::wstring appDataDir();               // %APPDATA%\Grammatik (created)
std::wstring processNameForPid(DWORD pid); // lower-case "notepad.exe"

void logInit(bool toFile);
void log(const char* fmt, ...);

// Per-monitor DPI scale for a screen point (1.0 = 96 dpi).
float dpiScaleAt(POINT pt);

} // namespace gk::win
