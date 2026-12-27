#pragma once
#include <windows.h>

namespace gk::win {

// Reports left clicks anywhere on screen without consuming them, via a
// low-level mouse hook. A click (button down and up at about the same spot)
// is posted to `notify` as `msg` with the screen point in lParam
// (GET_X_LPARAM / GET_Y_LPARAM). Install it only while needed: the hook runs
// on every mouse event in the system. One instance at a time; UI thread only.
class ClickWatcher {
public:
    ClickWatcher(HWND notify, UINT msg) : notify_(notify), msg_(msg) {}
    ~ClickWatcher() { stop(); }
    void start();
    void stop();
    bool active() const { return hook_ != nullptr; }

private:
    static LRESULT CALLBACK proc(int code, WPARAM w, LPARAM l);
    HWND notify_;
    UINT msg_;
    HHOOK hook_ = nullptr;
    POINT down_{};
    bool pressed_ = false;
};

} // namespace gk::win
