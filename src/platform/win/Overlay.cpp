#include "platform/win/Overlay.h"
#include "platform/win/WinUtil.h"
#include "app/resource.h"

#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>
#include <windowsx.h>
#include <shlwapi.h>

#include <algorithm>
#include <climits>
#include <cmath>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "shlwapi.lib")

namespace gk::win {

namespace {

constexpr wchar_t kBadgeClass[] = L"GrammatikBadge";
constexpr wchar_t kPopupClass[] = L"GrammatikPopup";
constexpr wchar_t kUnderlineClass[] = L"GrammatikUnderlines";

ULONG_PTR g_gdiplusToken = 0;
void ensureGdiplus() {
    if (g_gdiplusToken) return;
    Gdiplus::GdiplusStartupInput in;
    Gdiplus::GdiplusStartup(&g_gdiplusToken, &in, nullptr);
}

// The logo PNG (assets/logo-256.png) is embedded as an RCDATA resource.
Gdiplus::Bitmap* logoBitmap() {
    static Gdiplus::Bitmap* bmp = nullptr;
    static bool tried = false;
    if (tried) return bmp;
    tried = true;
    ensureGdiplus();
    HMODULE mod = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(mod, MAKEINTRESOURCEW(IDR_LOGO_PNG), RT_RCDATA);
    if (!res) return nullptr;
    DWORD size = SizeofResource(mod, res);
    const void* data = LockResource(LoadResource(mod, res));
    if (!data || !size) return nullptr;
    IStream* stream = SHCreateMemStream((const BYTE*)data, size);
    if (!stream) return nullptr;
    bmp = Gdiplus::Bitmap::FromStream(stream);
    stream->Release();
    if (bmp && bmp->GetLastStatus() != Gdiplus::Ok) {
        delete bmp;
        bmp = nullptr;
    }
    return bmp;
}

// Draws the logo into (x, y, w, h) with the given opacity.
void drawLogo(Gdiplus::Graphics& g, float x, float y, float w, float h, BYTE alpha) {
    Gdiplus::Bitmap* logo = logoBitmap();
    if (!logo) {
        Gdiplus::SolidBrush tile(Gdiplus::Color(alpha, 0x07, 0x79, 0xCB));
        g.FillRectangle(&tile, x, y, w, h);
        return;
    }
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    Gdiplus::ColorMatrix cm = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, alpha / 255.f, 0}, {0, 0, 0, 0, 1}}};
    Gdiplus::ImageAttributes ia;
    ia.SetColorMatrix(&cm);
    ia.SetWrapMode(Gdiplus::WrapModeTileFlipXY);  // avoids dark fringes at the edges when scaling
    g.DrawImage(logo, Gdiplus::RectF(x, y, w, h), 0, 0, (Gdiplus::REAL)logo->GetWidth(), (Gdiplus::REAL)logo->GetHeight(),
                Gdiplus::UnitPixel, &ia);
}

HBITMAP createDib(int w, int h, void** bits) {
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    return CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, bits, nullptr, 0);
}

HFONT makeFont(float px, int weight, bool strike = false, bool italic = false) {
    return CreateFontW(-(int)std::lround(px), 0, 0, 0, weight, italic, FALSE, strike, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}

RECT workAreaFor(const RECT& r) {
    HMONITOR mon = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    return mi.rcWork;
}

} // namespace

HBITMAP renderLogo(int size, bool dimmed) {
    ensureGdiplus();
    void* bits = nullptr;
    HBITMAP bmp = createDib(size, size, &bits);
    if (!bmp) return nullptr;
    memset(bits, 0, size_t(size) * size * 4);
    Gdiplus::Bitmap b(size, size, size * 4, PixelFormat32bppPARGB, (BYTE*)bits);
    Gdiplus::Graphics g(&b);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    drawLogo(g, 0, 0, (float)size, (float)size, dimmed ? 140 : 255);
    return bmp;
}

HICON makeLogoIcon(int size) {
    HBITMAP color = renderLogo(size, false);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO ii{TRUE, 0, 0, mask, color};
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(color);
    DeleteObject(mask);
    return icon;
}

// ---------------------------------------------------------------- Badge

Badge::Badge() = default;
Badge::~Badge() {
    if (hwnd_) DestroyWindow(hwnd_);
}

bool Badge::create(HINSTANCE inst, std::function<void()> onClick) {
    ensureGdiplus();
    onClick_ = std::move(onClick);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_HAND);
    wc.lpszClassName = kBadgeClass;
    RegisterClassExW(&wc);
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kBadgeClass, L"",
                            WS_POPUP, 0, 0, size_, size_, nullptr, nullptr, inst, this);
    return hwnd_ != nullptr;
}

RECT Badge::rect() const {
    return {pos_.x, pos_.y, pos_.x + size_, pos_.y + size_};
}

int Badge::logoSize(float dpiScale) const {
    return std::max(8, (int)std::lround(kBadgeSizeDip * dpiScale * userScale_));
}

int Badge::outerSize(float dpiScale) const {
    int logo = logoSize(dpiScale);
    return logo + (int)std::lround(logo * kBadgeMargin);
}

void Badge::show(const RECT& anchor, BadgeState state, int count) {
    if (state == BadgeState::Hidden) return hide();
    POINT c{anchor.right, (anchor.top + anchor.bottom) / 2};
    float scale = dpiScaleAt(c);
    const int logo = logoSize(scale), outer = outerSize(scale);
    const bool resized = logo != logo_ || outer != size_;
    logo_ = logo;
    size_ = outer;
    // The logo (bottom-left of the window) is centred on the line; the
    // indicator overhang goes above it.
    int lineH = anchor.bottom - anchor.top;
    POINT p{anchor.right + (int)std::lround(6 * scale), anchor.top + (lineH - logo) / 2 - (outer - logo)};
    RECT wa = workAreaFor(anchor);
    p.x = std::clamp(p.x, wa.left, (LONG)(wa.right - size_));
    p.y = std::clamp(p.y, wa.top, (LONG)(wa.bottom - size_));
    bool changed = !visible_ || resized || state != state_ || count != count_ || p.x != pos_.x || p.y != pos_.y;
    state_ = state;
    count_ = count;
    pos_ = p;
    if (!changed) return;
    redraw();
    if (!visible_) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        visible_ = true;
    }
}

void Badge::hide() {
    if (!visible_) return;
    ShowWindow(hwnd_, SW_HIDE);
    visible_ = false;
    state_ = BadgeState::Hidden;
}

void Badge::redraw() {
    const int s = size_;
    void* bits = nullptr;
    HBITMAP dib = createDib(s, s, &bits);
    if (!dib) return;
    memset(bits, 0, size_t(s) * s * 4);
    {
        Gdiplus::Bitmap b(s, s, s * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Gdiplus::Graphics g(&b);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        const bool dim = state_ == BadgeState::Checking || state_ == BadgeState::Error;
        const float L = (float)logo_;
        drawLogo(g, 0, (float)(s - logo_), L, L, dim ? 120 : 255);

        // Indicators: top-right corner of the window, overlapping only the
        // logo's corner.
        if (state_ == BadgeState::Issues && count_ > 0) {
            float d = L * 0.56f;
            float x = s - d - 0.5f, y = 0.5f;
            Gdiplus::SolidBrush red(Gdiplus::Color(255, 0xE5, 0x39, 0x35));
            Gdiplus::Pen ring(Gdiplus::Color(255, 255, 255, 255), std::max(1.f, L / 24.f));
            g.FillEllipse(&red, x, y, d, d);
            g.DrawEllipse(&ring, x, y, d, d);
            std::wstring num = count_ > 9 ? L"9+" : std::to_wstring(count_);
            Gdiplus::FontFamily ff(L"Segoe UI");
            Gdiplus::Font f(&ff, d * (count_ > 9 ? 0.5f : 0.68f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::StringFormat sf;
            sf.SetAlignment(Gdiplus::StringAlignmentCenter);
            sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            Gdiplus::SolidBrush white(Gdiplus::Color(255, 255, 255, 255));
            g.DrawString(num.c_str(), -1, &f, Gdiplus::RectF(x, y + d * 0.02f, d, d), &sf, &white);
        } else if (state_ == BadgeState::Clean) {
            float d = L * 0.36f;
            float x = s - d - 0.5f - L * 0.06f, y = 0.5f + L * 0.06f;
            Gdiplus::SolidBrush green(Gdiplus::Color(255, 0x2E, 0xAD, 0x5B));
            Gdiplus::Pen ring(Gdiplus::Color(255, 255, 255, 255), std::max(1.f, L / 24.f));
            g.FillEllipse(&green, x, y, d, d);
            g.DrawEllipse(&ring, x, y, d, d);
        } else if (state_ == BadgeState::Checking) {
            float d = L * 0.30f;
            float x = s - d - 0.5f - L * 0.08f, y = 0.5f + L * 0.08f;
            Gdiplus::SolidBrush amber(Gdiplus::Color(255, 0xF5, 0xA6, 0x23));
            g.FillEllipse(&amber, x, y, d, d);
        }
    }
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HGDIOBJ old = SelectObject(mem, dib);
    SIZE sz{s, s};
    POINT src{0, 0};
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd_, screen, &pos_, &sz, mem, &src, 0, &bf, ULW_ALPHA);
    SelectObject(mem, old);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    DeleteObject(dib);
}

LRESULT CALLBACK Badge::wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) {
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    }
    auto* self = (Badge*)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (m) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_LBUTTONUP:
            if (self && self->onClick_) self->onClick_();
            return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------------------------------------------------------------- Underlines

Underlines::Underlines() = default;
Underlines::~Underlines() {
    if (hwnd_) DestroyWindow(hwnd_);
}

bool Underlines::create(HINSTANCE inst) {
    ensureGdiplus();
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = inst;
    wc.lpszClassName = kUnderlineClass;
    RegisterClassExW(&wc);
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            kUnderlineClass, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    return hwnd_ != nullptr;
}

void Underlines::show(const std::vector<RECT>& rects) {
    if (!hwnd_) return;
    if (rects.empty()) return hide();
    if (visible_ && rects.size() == rects_.size() && memcmp(rects.data(), rects_.data(), rects.size() * sizeof(RECT)) == 0)
        return;
    rects_ = rects;

    // A straight, round-capped bar resting on the bottom of each text rectangle.
    // Whole-pixel thickness keeps its long edges crisp.
    const float scale = dpiScaleAt({rects[0].left, rects[0].bottom});
    const float width = std::max(2.0f, std::round(2.5f * scale));
    const float pad = width / 2 + 1;
    auto baseline = [&](const RECT& r) { return r.bottom - width / 2; };

    RECT box{LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
    for (auto& r : rects) {
        box.left = std::min(box.left, r.left);
        box.right = std::max(box.right, r.right);
        box.top = std::min(box.top, (LONG)std::floor(baseline(r) - pad));
        box.bottom = std::max(box.bottom, (LONG)std::ceil(baseline(r) + pad));
    }
    InflateRect(&box, 2, 0);
    const int w = box.right - box.left, h = box.bottom - box.top;
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return hide();

    void* bits = nullptr;
    HBITMAP dib = createDib(w, h, &bits);
    if (!dib) return hide();
    memset(bits, 0, size_t(w) * h * 4);
    {
        Gdiplus::Bitmap b(w, h, w * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Gdiplus::Graphics g(&b);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        Gdiplus::Pen pen(Gdiplus::Color(235, 0xE5, 0x39, 0x35), width);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        for (auto& r : rects) {
            const float x0 = (float)(r.left - box.left), x1 = (float)(r.right - box.left);
            const float y = baseline(r) - box.top;
            if (x1 - x0 < 2) continue;
            // Caps extend half the width past each end; inset so they stay under the text.
            const float inset = std::min(width / 2, (x1 - x0) / 2 - 0.5f);
            g.DrawLine(&pen, x0 + inset, y, x1 - inset, y);
        }
    }
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HGDIOBJ old = SelectObject(mem, dib);
    POINT pos{box.left, box.top};
    SIZE sz{w, h};
    POINT src{0, 0};
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd_, screen, &pos, &sz, mem, &src, 0, &bf, ULW_ALPHA);
    SelectObject(mem, old);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    DeleteObject(dib);
    if (!visible_) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        visible_ = true;
    }
}

void Underlines::hide() {
    rects_.clear();
    if (!visible_) return;
    ShowWindow(hwnd_, SW_HIDE);
    visible_ = false;
}

// ---------------------------------------------------------------- Popup

Popup::Popup() = default;
Popup::~Popup() {
    if (hwnd_) DestroyWindow(hwnd_);
}

bool Popup::create(HINSTANCE inst, std::function<void(int)> onItemClick) {
    onItemClick_ = std::move(onItemClick);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kPopupClass;
    RegisterClassExW(&wc);
    hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kPopupClass, L"", WS_POPUP, 0, 0, 10,
                            10, nullptr, nullptr, inst, this);
    if (hwnd_) {
        DWORD pref = 2;  // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd_, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &pref, sizeof(pref));
    }
    return hwnd_ != nullptr;
}

void Popup::show(const RECT& anchor, const PopupModel& model, bool alignLeft) {
    anchor_ = anchor;
    alignLeft_ = alignLeft;
    model_ = model;
    layoutAndPaint();
    if (!visible_) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        visible_ = true;
    }
}

void Popup::update(const PopupModel& model) {
    model_ = model;
    if (visible_) layoutAndPaint();
}

RECT Popup::rect() const {
    RECT r{};
    if (visible_) GetWindowRect(hwnd_, &r);
    return r;
}

void Popup::hide() {
    if (!visible_) return;
    ShowWindow(hwnd_, SW_HIDE);
    visible_ = false;
}

namespace {
struct Palette {
    COLORREF bg = RGB(255, 255, 255);
    COLORREF border = RGB(0xD0, 0xD7, 0xE2);
    COLORREF text = RGB(0x1F, 0x23, 0x28);
    COLORREF muted = RGB(0x6A, 0x73, 0x7D);
    COLORREF del = RGB(0xC6, 0x28, 0x28);
    COLORREF ins = RGB(0x1B, 0x7F, 0x3B);
    COLORREF current = RGB(0xE8, 0xF2, 0xFC);
    COLORREF accent = RGB(0x07, 0x79, 0xCB);
};

COLORREF kindColor(const std::wstring& k) {
    if (k == L"Spelling") return RGB(0xE5, 0x39, 0x35);
    if (k == L"Punctuation") return RGB(0xF5, 0xA6, 0x23);
    if (k == L"Grammar") return RGB(0x07, 0x79, 0xCB);
    return RGB(0x8E, 0x44, 0xAD);
}
} // namespace

void Popup::layoutAndPaint() {
    POINT c{anchor_.left, anchor_.bottom};
    scale_ = dpiScaleAt(c);
    auto S = [&](float v) { return (int)std::lround(v * scale_); };
    const int width = S(380), pad = S(12);
    Palette pal;

    HFONT fTitle = makeFont(14.f * scale_, FW_SEMIBOLD);
    HFONT fSmall = makeFont(11.5f * scale_, FW_NORMAL);
    HFONT fOrig = makeFont(13.5f * scale_, FW_NORMAL, true);
    HFONT fRepl = makeFont(13.5f * scale_, FW_SEMIBOLD);
    HFONT fBody = makeFont(13.5f * scale_, FW_NORMAL);

    HDC screen = GetDC(nullptr);
    HDC mdc = CreateCompatibleDC(screen);

    // ---- measure
    auto measure = [&](HFONT f, const std::wstring& s, int w, UINT flags) {
        HGDIOBJ o = SelectObject(mdc, f);
        RECT r{0, 0, w, 0};
        DrawTextW(mdc, s.empty() ? L" " : s.c_str(), -1, &r, DT_CALCRECT | flags | DT_NOPREFIX);
        SelectObject(mdc, o);
        return r;
    };
    const int titleH = S(36);
    int contentH = 0;
    const int maxItems = 6;
    size_t first = 0, last = model_.items.size();
    if (model_.mode == PopupModel::Suggestions && model_.items.size() > (size_t)maxItems) {
        size_t cur = 0;
        for (size_t i = 0; i < model_.items.size(); ++i) if (model_.items[i].current) cur = i;
        first = cur >= 2 ? cur - 2 : 0;
        if (first + maxItems > model_.items.size()) first = model_.items.size() - maxItems;
        last = first + maxItems;
    }
    std::vector<int> rowH;
    if (model_.mode == PopupModel::Suggestions) {
        for (size_t i = first; i < last; ++i) {
            auto& it = model_.items[i];
            std::wstring line = (it.original.empty() ? L"\x2205" : it.original) + L"  \x2192  " + it.replacement;
            RECT r = measure(fRepl, line, width - pad * 2 - S(8), DT_WORDBREAK);
            int h = S(6) + S(15) + (r.bottom - r.top) + S(8);
            rowH.push_back(h);
            contentH += h;
        }
    } else {
        RECT r = measure(fBody, model_.body, width - pad * 2, DT_WORDBREAK);
        contentH = std::min<int>(r.bottom - r.top, S(320)) + S(8);
    }
    int hintsH = 0;
    for (auto& h : model_.hints) {
        RECT r = measure(fSmall, h, width - pad * 2, DT_WORDBREAK);
        hintsH += r.bottom - r.top + S(2);
    }
    const int height = titleH + contentH + (hintsH ? hintsH + S(14) : S(4)) + S(4);

    // ---- position: below the anchor (right-aligned to the badge, or starting
    // under the word); flip above if needed
    RECT wa = workAreaFor(anchor_);
    int x = alignLeft_ ? anchor_.left : anchor_.right - width;
    int y = anchor_.bottom + S(4);
    if (y + height > wa.bottom) y = anchor_.top - height - S(4);
    x = std::clamp(x, (int)wa.left + S(4), (int)wa.right - width - S(4));
    y = std::clamp(y, (int)wa.top + S(4), std::max((int)wa.top + S(4), (int)wa.bottom - height - S(4)));
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);

    // ---- paint into a back buffer
    HBITMAP bmp = CreateCompatibleBitmap(screen, width, height);
    HGDIOBJ oldBmp = SelectObject(mdc, bmp);
    SetBkMode(mdc, TRANSPARENT);
    RECT all{0, 0, width, height};
    HBRUSH bg = CreateSolidBrush(pal.bg);
    FillRect(mdc, &all, bg);
    DeleteObject(bg);
    HBRUSH border = CreateSolidBrush(pal.border);
    FrameRect(mdc, &all, border);
    DeleteObject(border);

    // title with logo
    {
        int ls = S(20);
        HBITMAP logo = renderLogo(ls, false);
        HDC ldc = CreateCompatibleDC(mdc);
        HGDIOBJ lo = SelectObject(ldc, logo);
        BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        AlphaBlend(mdc, pad, (titleH - ls) / 2, ls, ls, ldc, 0, 0, ls, ls, bf);
        SelectObject(ldc, lo);
        DeleteDC(ldc);
        DeleteObject(logo);
        SelectObject(mdc, fTitle);
        SetTextColor(mdc, pal.text);
        RECT tr{pad + ls + S(8), 0, width - pad, titleH};
        std::wstring title = model_.title + (model_.busy ? L"  \x2026" : L"");
        DrawTextW(mdc, title.c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    int yy = titleH;
    itemRects_.assign(model_.items.size(), RECT{0, 0, 0, 0});
    if (model_.mode == PopupModel::Suggestions) {
        for (size_t i = first; i < last; ++i) {
            auto& it = model_.items[i];
            int h = rowH[i - first];
            RECT row{1, yy, width - 1, yy + h};
            itemRects_[i] = row;
            if (it.current) {
                HBRUSH cb = CreateSolidBrush(pal.current);
                FillRect(mdc, &row, cb);
                DeleteObject(cb);
            }
            RECT bar{pad - S(6), yy + S(6), pad - S(3), yy + h - S(6)};
            HBRUSH kb = CreateSolidBrush(kindColor(it.kind));
            FillRect(mdc, &bar, kb);
            DeleteObject(kb);

            SelectObject(mdc, fSmall);
            SetTextColor(mdc, pal.muted);
            RECT kr{pad + S(4), yy + S(5), width - pad, yy + S(5) + S(15)};
            DrawTextW(mdc, it.kind.c_str(), -1, &kr, DT_SINGLELINE | DT_NOPREFIX);

            // original (struck through) -> replacement, drawn as runs that wrap together
            int lx = pad + S(4), ly = yy + S(6) + S(15);
            const int right = width - pad;
            auto run = [&](HFONT f, COLORREF col, const std::wstring& s) {
                SelectObject(mdc, f);
                SetTextColor(mdc, col);
                TEXTMETRICW tm;
                GetTextMetricsW(mdc, &tm);
                size_t p = 0;
                while (p < s.size()) {
                    // take one word (with trailing space) at a time
                    size_t e = s.find(L' ', p);
                    e = (e == std::wstring::npos) ? s.size() : e + 1;
                    std::wstring w = s.substr(p, e - p);
                    SIZE sz;
                    GetTextExtentPoint32W(mdc, w.c_str(), (int)w.size(), &sz);
                    if (lx + sz.cx > right && lx > pad + S(4)) {
                        lx = pad + S(4);
                        ly += tm.tmHeight;
                    }
                    TextOutW(mdc, lx, ly, w.c_str(), (int)w.size());
                    lx += sz.cx;
                    p = e;
                }
            };
            run(fOrig, pal.del, it.original.empty() ? L"\x2205" : it.original);
            run(fBody, pal.muted, L"  \x2192  ");
            run(fRepl, pal.ins, it.replacement.empty() ? L"(remove)" : it.replacement);
            yy += h;
        }
    } else {
        SelectObject(mdc, fBody);
        SetTextColor(mdc, model_.mode == PopupModel::Message ? pal.muted : pal.text);
        RECT br{pad, yy, width - pad, yy + contentH - S(8)};
        DrawTextW(mdc, model_.body.c_str(), -1, &br, DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS);
        yy += contentH;
    }

    if (hintsH) {
        HPEN pen = CreatePen(PS_SOLID, 1, pal.border);
        HGDIOBJ op = SelectObject(mdc, pen);
        MoveToEx(mdc, pad, yy + S(6), nullptr);
        LineTo(mdc, width - pad, yy + S(6));
        SelectObject(mdc, op);
        DeleteObject(pen);
        yy += S(10);
        SelectObject(mdc, fSmall);
        SetTextColor(mdc, pal.muted);
        for (auto& h : model_.hints) {
            RECT r{pad, yy, width - pad, height};
            RECT m = measure(fSmall, h, width - pad * 2, DT_WORDBREAK);
            SelectObject(mdc, fSmall);
            DrawTextW(mdc, h.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
            yy += m.bottom - m.top + S(2);
        }
    }

    HDC wdc = GetDC(hwnd_);
    BitBlt(wdc, 0, 0, width, height, mdc, 0, 0, SRCCOPY);
    ReleaseDC(hwnd_, wdc);

    // keep the buffer for WM_PAINT
    HBITMAP prev = (HBITMAP)GetPropW(hwnd_, L"gk.buf");
    if (prev) DeleteObject(prev);
    SelectObject(mdc, oldBmp);
    SetPropW(hwnd_, L"gk.buf", bmp);

    DeleteDC(mdc);
    ReleaseDC(nullptr, screen);
    for (HFONT f : {fTitle, fSmall, fOrig, fRepl, fBody}) DeleteObject(f);
}

LRESULT CALLBACK Popup::wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) {
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    }
    auto* self = (Popup*)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (m) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            if (HBITMAP bmp = (HBITMAP)GetPropW(h, L"gk.buf")) {
                HDC mdc = CreateCompatibleDC(dc);
                HGDIOBJ o = SelectObject(mdc, bmp);
                RECT rc;
                GetClientRect(h, &rc);
                BitBlt(dc, 0, 0, rc.right, rc.bottom, mdc, 0, 0, SRCCOPY);
                SelectObject(mdc, o);
                DeleteDC(mdc);
            }
            EndPaint(h, &ps);
            return 0;
        }
        case WM_LBUTTONUP:
            if (self && self->onItemClick_) {
                POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                for (size_t i = 0; i < self->itemRects_.size(); ++i) {
                    if (PtInRect(&self->itemRects_[i], p)) {
                        self->onItemClick_((int)i);
                        break;
                    }
                }
            }
            return 0;
        case WM_DESTROY:
            if (HBITMAP bmp = (HBITMAP)RemovePropW(h, L"gk.buf")) DeleteObject(bmp);
            return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

} // namespace gk::win
