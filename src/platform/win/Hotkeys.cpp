#include "platform/win/Hotkeys.h"
#include "platform/win/WinUtil.h"

#include <cctype>
#include <vector>

namespace gk::win {

namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

std::vector<std::string> splitPlus(const std::string& s) {
    std::vector<std::string> parts;
    std::string cur;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '+' && !cur.empty()) {
            parts.push_back(cur);
            cur.clear();
        } else if (c != ' ') {
            cur += c;
        }
    }
    if (!cur.empty()) parts.push_back(cur);
    return parts;
}

UINT keyToVk(const std::string& k) {
    std::string l = lower(k);
    if (l.size() == 1) {
        char c = (char)toupper((unsigned char)l[0]);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return (UINT)c;
        SHORT r = VkKeyScanA(l[0]);
        if (r != -1) return LOBYTE(r);
    }
    if (l.size() >= 2 && l[0] == 'f' && isdigit((unsigned char)l[1])) {
        int n = atoi(l.c_str() + 1);
        if (n >= 1 && n <= 24) return VK_F1 + n - 1;
    }
    struct { const char* name; UINT vk; } table[] = {
        {"enter", VK_RETURN}, {"return", VK_RETURN}, {"space", VK_SPACE}, {"tab", VK_TAB}, {"esc", VK_ESCAPE},
        {"escape", VK_ESCAPE}, {"backspace", VK_BACK}, {"delete", VK_DELETE}, {"del", VK_DELETE}, {"insert", VK_INSERT},
        {"home", VK_HOME}, {"end", VK_END}, {"pageup", VK_PRIOR}, {"pagedown", VK_NEXT}, {"left", VK_LEFT},
        {"right", VK_RIGHT}, {"up", VK_UP}, {"down", VK_DOWN}, {"pause", VK_PAUSE},
    };
    for (auto& e : table) if (l == e.name) return e.vk;
    return 0;
}
} // namespace

HotkeySpec parseHotkey(const std::string& s) {
    HotkeySpec h;
    for (auto& p : splitPlus(s)) {
        std::string l = lower(p);
        if (l == "ctrl" || l == "control") h.modifiers |= MOD_CONTROL;
        else if (l == "alt") h.modifiers |= MOD_ALT;
        else if (l == "shift") h.modifiers |= MOD_SHIFT;
        else if (l == "win") h.modifiers |= MOD_WIN;
        else h.vk = keyToVk(p);
    }
    return h;
}

std::wstring hotkeyLabel(const std::string& s) {
    std::wstring w = utf8ToW(s);
    auto rep = [&](const std::wstring& a, const std::wstring& b) {
        for (size_t p = w.find(a); p != std::wstring::npos; p = w.find(a, p + b.size())) w.replace(p, a.size(), b);
    };
    rep(L"Right", L"\x2192");
    rep(L"Left", L"\x2190");
    rep(L"Down", L"\x2193");
    rep(L"Up", L"\x2191");
    rep(L"Enter", L"Enter");
    return w;
}

Hotkeys::~Hotkeys() { clear(); }

bool Hotkeys::set(int id, const std::string& spec) {
    if (id < 0 || id >= 16) return false;
    Entry& e = entries_[id];
    if (e.registered) {
        UnregisterHotKey(hwnd_, id);
        e.registered = false;
    }
    e.spec = parseHotkey(spec);
    if (!e.spec.valid()) {
        log("invalid hotkey: %s", spec.c_str());
        return false;
    }
    if (e.wanted) {
        e.registered = RegisterHotKey(hwnd_, id, e.spec.modifiers | MOD_NOREPEAT, e.spec.vk) != 0;
        if (!e.registered) log("hotkey %s is taken by another app", spec.c_str());
        return e.registered;
    }
    return true;
}

void Hotkeys::enable(int id, bool on) {
    if (id < 0 || id >= 16) return;
    Entry& e = entries_[id];
    e.wanted = on;
    if (on && !e.registered && e.spec.valid()) {
        e.registered = RegisterHotKey(hwnd_, id, e.spec.modifiers | MOD_NOREPEAT, e.spec.vk) != 0;
    } else if (!on && e.registered) {
        UnregisterHotKey(hwnd_, id);
        e.registered = false;
    }
}

void Hotkeys::clear() {
    for (int i = 0; i < 16; ++i) {
        if (entries_[i].registered) UnregisterHotKey(hwnd_, i);
        entries_[i] = Entry{};
    }
}

} // namespace gk::win
