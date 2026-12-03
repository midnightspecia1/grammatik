#pragma once
#include <windows.h>

#include <string>

namespace gk::win {

struct HotkeySpec {
    UINT modifiers = 0;   // MOD_*
    UINT vk = 0;
    bool valid() const { return vk != 0; }
};

// Parses "Ctrl+Alt+Enter", "Ctrl+Shift+F9", "Win+Alt+G" ...
HotkeySpec parseHotkey(const std::string& s);
std::wstring hotkeyLabel(const std::string& s);   // display form, e.g. "Ctrl+Alt+→"

class Hotkeys {
public:
    explicit Hotkeys(HWND hwnd) : hwnd_(hwnd) {}
    ~Hotkeys();
    // Registers (or re-registers) hotkey `id`. Returns false if the combination is taken.
    bool set(int id, const std::string& spec);
    void enable(int id, bool on);
    void clear();

private:
    struct Entry { HotkeySpec spec; bool registered = false; bool wanted = false; };
    HWND hwnd_;
    Entry entries_[16];
};

} // namespace gk::win
