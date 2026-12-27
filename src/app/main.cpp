#include "app/App.h"

#include "platform/win/Overlay.h"

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <shellapi.h>
#include <string>

namespace {
// Dev helper: grammatik.exe --render-logo out.png [size]
int renderLogoPng(const wchar_t* path, int size) {
    HBITMAP bmp = gk::win::renderLogo(size, false);
    BITMAP bm;
    GetObjectW(bmp, sizeof(bm), &bm);
    Gdiplus::Bitmap b(bm.bmWidth, bm.bmHeight, bm.bmWidthBytes, PixelFormat32bppPARGB, (BYTE*)bm.bmBits);
    CLSID png;
    CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
    Gdiplus::Status st = b.Save(path, &png, nullptr);
    DeleteObject(bmp);
    return st == Gdiplus::Ok ? 0 : 1;
}
} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argc >= 3 && std::wstring(argv[1]) == L"--render-logo")
        return renderLogoPng(argv[2], argc >= 4 ? _wtoi(argv[3]) : 256);
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\GrammatikSingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, L"Grammatik is already running (see the tray icon).", L"Grammatik", MB_ICONINFORMATION);
        return 0;
    }
    gk::App app;
    if (!app.init(inst)) return 1;
    int rc = app.run();
    CloseHandle(single);
    return rc;
}
