#pragma once
#include "core/Types.h"

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace gk::win {

// Renders the Grammatik logo (rounded blue tile with a "G" and its blue shadow).
// Returns a 32-bit premultiplied-alpha DIB section of size x size.
HBITMAP renderLogo(int size, bool dimmed);
HICON makeLogoIcon(int size);

// Badge size in device-independent pixels (scaled by monitor DPI).
constexpr int kBadgeSizeDip = 28;

enum class BadgeState { Hidden, Checking, Clean, Issues, Error };

// Small always-on-top, non-activating logo shown next to the current line.
class Badge {
public:
    Badge();
    ~Badge();
    bool create(HINSTANCE inst, std::function<void()> onClick);
    void show(const RECT& anchor, BadgeState state, int count);  // anchor = caret line rect (screen coords)
    void hide();
    bool visible() const { return visible_; }
    RECT rect() const;

private:
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    void redraw();
    HWND hwnd_ = nullptr;
    std::function<void()> onClick_;
    BadgeState state_ = BadgeState::Hidden;
    int count_ = 0;
    int size_ = kBadgeSizeDip;
    POINT pos_{};
    bool visible_ = false;
};

struct PopupItem {
    std::wstring original;
    std::wstring replacement;
    std::wstring kind;
    bool current = false;
};

struct PopupModel {
    enum Mode { Suggestions, Rewrite, Message } mode = Message;
    std::wstring title;
    std::vector<PopupItem> items;       // Suggestions
    std::wstring body;                  // Rewrite result / message
    std::vector<std::wstring> hints;    // footer lines: hotkey hints
    bool busy = false;
};

// Suggestion list / rewrite preview. Never takes focus, so the user's text
// field keeps the keyboard and our global hotkeys keep working.
class Popup {
public:
    Popup();
    ~Popup();
    bool create(HINSTANCE inst, std::function<void(int)> onItemClick);
    void show(const RECT& anchor, const PopupModel& model);  // anchor = badge rect
    void update(const PopupModel& model);
    void hide();
    bool visible() const { return visible_; }

private:
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    void layoutAndPaint();
    HWND hwnd_ = nullptr;
    std::function<void(int)> onItemClick_;
    PopupModel model_;
    RECT anchor_{};
    bool visible_ = false;
    std::vector<RECT> itemRects_;
    float scale_ = 1.0f;
};

} // namespace gk::win
