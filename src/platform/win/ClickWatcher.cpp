#include "platform/win/ClickWatcher.h"

#include <cstdlib>

namespace gk::win {

namespace {
ClickWatcher* g_active = nullptr;
constexpr int kSlopPx = 4;   // more movement than this between down and up is a drag
} // namespace

void ClickWatcher::start() {
    if (hook_) return;
    hook_ = SetWindowsHookExW(WH_MOUSE_LL, proc, GetModuleHandleW(nullptr), 0);
    if (hook_) g_active = this;
    pressed_ = false;
}

void ClickWatcher::stop() {
    if (!hook_) return;
    UnhookWindowsHookEx(hook_);
    hook_ = nullptr;
    if (g_active == this) g_active = nullptr;
}

LRESULT CALLBACK ClickWatcher::proc(int code, WPARAM w, LPARAM l) {
    ClickWatcher* self = g_active;
    if (code == HC_ACTION && self) {
        const auto* m = (const MSLLHOOKSTRUCT*)l;
        if (w == WM_LBUTTONDOWN) {
            self->down_ = m->pt;
            self->pressed_ = true;
        } else if (w == WM_LBUTTONUP && self->pressed_) {
            self->pressed_ = false;
            if (std::abs(m->pt.x - self->down_.x) <= kSlopPx && std::abs(m->pt.y - self->down_.y) <= kSlopPx)
                PostMessageW(self->notify_, self->msg_, 0, MAKELPARAM((short)m->pt.x, (short)m->pt.y));
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}

} // namespace gk::win
