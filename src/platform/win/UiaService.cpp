#include "platform/win/UiaService.h"
#include "platform/win/WinUtil.h"

#include <ole2.h>
#include <UIAutomation.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>

using Microsoft::WRL::ComPtr;

namespace gk::win {

namespace {

constexpr DWORD kPollMs = 200;

std::u16string bstrToU16(BSTR b) {
    if (!b) return {};
    return std::u16string(reinterpret_cast<const char16_t*>(b), SysStringLen(b));
}

bool rectFromArray(SAFEARRAY* sa, RECT& out) {
    if (!sa) return false;
    double* data = nullptr;
    LONG lb = 0, ub = -1;
    SafeArrayGetLBound(sa, 1, &lb);
    SafeArrayGetUBound(sa, 1, &ub);
    LONG n = ub - lb + 1;
    bool ok = false;
    if (n >= 4 && SUCCEEDED(SafeArrayAccessData(sa, (void**)&data))) {
        // use the last rectangle (the line containing the end of the range)
        LONG i = (n / 4 - 1) * 4;
        out.left = (LONG)data[i];
        out.top = (LONG)data[i + 1];
        out.right = (LONG)(data[i] + std::max(1.0, data[i + 2]));
        out.bottom = (LONG)(data[i + 1] + data[i + 3]);
        ok = data[i + 3] > 0;
        SafeArrayUnaccessData(sa);
    }
    SafeArrayDestroy(sa);
    return ok;
}

// All rectangles of a range (one per line it spans), in screen coordinates.
void allRangeRects(IUIAutomationTextRange* r, std::vector<RECT>& out) {
    SAFEARRAY* sa = nullptr;
    if (FAILED(r->GetBoundingRectangles(&sa)) || !sa) return;
    double* data = nullptr;
    LONG lb = 0, ub = -1;
    SafeArrayGetLBound(sa, 1, &lb);
    SafeArrayGetUBound(sa, 1, &ub);
    LONG n = ub - lb + 1;
    if (n >= 4 && SUCCEEDED(SafeArrayAccessData(sa, (void**)&data))) {
        for (LONG i = 0; i + 3 < n; i += 4) {
            if (data[i + 2] <= 0 || data[i + 3] <= 0) continue;
            out.push_back({(LONG)data[i], (LONG)data[i + 1], (LONG)(data[i] + data[i + 2]), (LONG)(data[i + 1] + data[i + 3])});
        }
        SafeArrayUnaccessData(sa);
    }
    SafeArrayDestroy(sa);
}

bool sameRects(const std::vector<RECT>& a, const std::vector<RECT>& b) {
    return a.size() == b.size() && (a.empty() || memcmp(a.data(), b.data(), a.size() * sizeof(RECT)) == 0);
}

bool rangeRect(IUIAutomationTextRange* r, RECT& out) {
    SAFEARRAY* sa = nullptr;
    if (FAILED(r->GetBoundingRectangles(&sa))) return false;
    return rectFromArray(sa, out);
}

uint64_t hashRuntimeId(IUIAutomationElement* el, HWND hwnd) {
    uint64_t h = 1469598103934665603ull ^ (uint64_t)(uintptr_t)hwnd;
    SAFEARRAY* sa = nullptr;
    if (SUCCEEDED(el->GetRuntimeId(&sa)) && sa) {
        int* data = nullptr;
        LONG lb = 0, ub = -1;
        SafeArrayGetLBound(sa, 1, &lb);
        SafeArrayGetUBound(sa, 1, &ub);
        if (SUCCEEDED(SafeArrayAccessData(sa, (void**)&data))) {
            for (LONG i = 0; i <= ub - lb; ++i) h = (h ^ (uint32_t)data[i]) * 1099511628211ull;
            SafeArrayUnaccessData(sa);
        }
        SafeArrayDestroy(sa);
    }
    return h ? h : 1;
}

bool modifiersDown() {
    const int keys[] = {VK_CONTROL, VK_MENU, VK_SHIFT, VK_LWIN, VK_RWIN};
    for (int k : keys) if (GetAsyncKeyState(k) & 0x8000) return true;
    return false;
}

void waitModifiersReleased() {
    auto t0 = std::chrono::steady_clock::now();
    while (modifiersDown() && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(3)) Sleep(15);
    Sleep(30);
}

void addKey(std::vector<INPUT>& v, WORD vk, bool up) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    v.push_back(in);
}

void typeText(const std::u16string& text) {
    std::vector<INPUT> v;
    for (char16_t c : text) {
        if (c == u'\r') continue;
        if (c == u'\n') {
            // Shift+Enter: newline without "send" in chat apps
            addKey(v, VK_SHIFT, false);
            addKey(v, VK_RETURN, false);
            addKey(v, VK_RETURN, true);
            addKey(v, VK_SHIFT, true);
            continue;
        }
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wScan = c;
        in.ki.dwFlags = KEYEVENTF_UNICODE;
        v.push_back(in);
        in.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        v.push_back(in);
    }
    if (!v.empty()) SendInput((UINT)v.size(), v.data(), sizeof(INPUT));
}

void pressDelete() {
    std::vector<INPUT> v;
    addKey(v, VK_DELETE, false);
    addKey(v, VK_DELETE, true);
    SendInput((UINT)v.size(), v.data(), sizeof(INPUT));
}

} // namespace

struct UiaService::Impl {
    ComPtr<IUIAutomation> uia;
    DWORD selfPid = GetCurrentProcessId();

    struct Focused {
        ComPtr<IUIAutomationElement> el;
        ComPtr<IUIAutomationTextPattern> text;
        ComPtr<IUIAutomationValuePattern> value;
        HWND hwnd = nullptr;
        DWORD pid = 0;
        uint64_t id = 0;
    };

    // Returns false if the focused element is not an editable text field.
    bool getFocused(Focused& f, const std::vector<std::wstring>& ignored, std::wstring* processOut) {
        ComPtr<IUIAutomationElement> el;
        if (FAILED(uia->GetFocusedElement(&el)) || !el) return false;

        int pid = 0;
        el->get_CurrentProcessId(&pid);
        if ((DWORD)pid == selfPid || pid == 0) return false;

        BOOL isPassword = FALSE;
        el->get_CurrentIsPassword(&isPassword);
        if (isPassword) return false;

        CONTROLTYPEID type = 0;
        el->get_CurrentControlType(&type);

        ComPtr<IUIAutomationValuePattern> value;
        ComPtr<IUIAutomationTextPattern> text;
        el->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value));
        el->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&text));

        BOOL readOnly = FALSE;
        bool hasValue = false;
        if (value) {
            hasValue = SUCCEEDED(value->get_CurrentIsReadOnly(&readOnly));
            if (hasValue && readOnly) return false;
        }

        std::wstring process = processNameForPid((DWORD)pid);
        {
            // diagnostics: log each distinct focused element once
            static uint64_t lastDiag = 0;
            uint64_t d = hashRuntimeId(el.Get(), nullptr);
            if (d != lastDiag) {
                lastDiag = d;
                log("UIA focus: %s type=%d text=%d value=%d ro=%d", wToUtf8(process).c_str(), (int)type, text ? 1 : 0,
                    value ? 1 : 0, (int)readOnly);
            }
        }
        for (auto& ig : ignored) if (process == ig) return false;

        bool editable = false;
        if (type == UIA_EditControlTypeId && (text || value)) editable = true;
        else if (hasValue && !readOnly && (text || type == UIA_ComboBoxControlTypeId)) editable = true;
        else if (type == UIA_DocumentControlTypeId && text) {
            // Browsers expose the whole page as a read-only Document; skip it unless it says it's writable.
            const bool browser = process == L"chrome.exe" || process == L"msedge.exe" || process == L"firefox.exe" ||
                                 process == L"brave.exe" || process == L"opera.exe" || process == L"vivaldi.exe";
            editable = browser ? (hasValue && !readOnly) : true;
        }
        if (!editable) return false;

        UIA_HWND nh = nullptr;
        el->get_CurrentNativeWindowHandle(&nh);
        HWND hwnd = (HWND)nh;
        if (!hwnd) hwnd = GetForegroundWindow();

        f.el = el;
        f.text = text;
        f.value = value;
        f.hwnd = hwnd;
        f.pid = (DWORD)pid;
        f.id = hashRuntimeId(el.Get(), hwnd);
        if (processOut) *processOut = process;
        return true;
    }

    bool readText(Focused& f, int maxLen, std::u16string& out, bool& tooLong) {
        tooLong = false;
        if (f.text) {
            ComPtr<IUIAutomationTextRange> doc;
            if (SUCCEEDED(f.text->get_DocumentRange(&doc)) && doc) {
                BSTR b = nullptr;
                if (SUCCEEDED(doc->GetText(maxLen + 1, &b))) {
                    out = bstrToU16(b);
                    SysFreeString(b);
                    if ((int)out.size() > maxLen) tooLong = true;
                    return true;
                }
            }
        }
        if (f.value) {
            BSTR b = nullptr;
            if (SUCCEEDED(f.value->get_CurrentValue(&b))) {
                out = bstrToU16(b);
                SysFreeString(b);
                if ((int)out.size() > maxLen) tooLong = true;
                return true;
            }
        }
        return false;
    }

    bool caretRect(Focused& f, RECT& out) {
        if (f.text) {
            ComPtr<IUIAutomationTextPattern2> tp2;
            if (SUCCEEDED(f.text.As(&tp2)) && tp2) {
                BOOL active = FALSE;
                ComPtr<IUIAutomationTextRange> caret;
                if (SUCCEEDED(tp2->GetCaretRange(&active, &caret)) && caret) {
                    if (rangeRect(caret.Get(), out)) return true;
                    // degenerate range: widen by one character either side
                    ComPtr<IUIAutomationTextRange> r;
                    int moved = 0;
                    if (SUCCEEDED(caret->Clone(&r))) {
                        r->MoveEndpointByUnit(TextPatternRangeEndpoint_Start, TextUnit_Character, -1, &moved);
                        if (moved && rangeRect(r.Get(), out)) {
                            out.left = out.right;
                            out.right = out.left + 1;
                            return true;
                        }
                    }
                    if (SUCCEEDED(caret->Clone(&r))) {
                        r->MoveEndpointByUnit(TextPatternRangeEndpoint_End, TextUnit_Character, 1, &moved);
                        if (moved && rangeRect(r.Get(), out)) {
                            out.right = out.left + 1;
                            return true;
                        }
                    }
                }
            }
        }
        // Win32 caret (classic edit controls, many native apps)
        GUITHREADINFO gti{sizeof(gti)};
        DWORD tid = GetWindowThreadProcessId(f.hwnd, nullptr);
        if (GetGUIThreadInfo(tid, &gti) && gti.hwndCaret && (gti.rcCaret.bottom > gti.rcCaret.top)) {
            POINT a{gti.rcCaret.left, gti.rcCaret.top}, b{gti.rcCaret.right, gti.rcCaret.bottom};
            ClientToScreen(gti.hwndCaret, &a);
            ClientToScreen(gti.hwndCaret, &b);
            out = {a.x, a.y, b.x, b.y};
            return true;
        }
        return false;
    }

    // Screen rectangles of the given ranges of `text`, clipped to `clip` (the
    // field), so text scrolled out of view is not underlined.
    // `index` receives, per rectangle, the index of the range it belongs to.
    std::vector<RECT> underlineRects(Focused& f, const std::u16string& text,
                                     const std::vector<std::pair<size_t, size_t>>& ranges, const RECT& clip,
                                     std::vector<size_t>& index) {
        std::vector<RECT> out, parts;
        index.clear();
        if (!f.text) return out;
        for (size_t i = 0; i < ranges.size(); ++i) {
            auto [start, len] = ranges[i];
            if (len == 0 || start + len > text.size()) continue;
            auto r = locate(f, start, len, text.substr(start, len));
            if (!r) continue;
            parts.clear();
            allRangeRects(r.Get(), parts);
            for (auto& p : parts) {
                RECT c{};
                if (IntersectRect(&c, &p, &clip)) {
                    out.push_back(c);
                    index.push_back(i);
                }
            }
        }
        return out;
    }

    // Finds the text range for [start, start+len) and checks it contains `expected`.
    ComPtr<IUIAutomationTextRange> locate(Focused& f, size_t start, size_t len, const std::u16string& expected) {
        ComPtr<IUIAutomationTextRange> doc, r;
        if (FAILED(f.text->get_DocumentRange(&doc)) || !doc) return nullptr;
        if (FAILED(doc->Clone(&r))) return nullptr;
        r->MoveEndpointByRange(TextPatternRangeEndpoint_End, r.Get(), TextPatternRangeEndpoint_Start);
        int moved = 0;
        if (start > 0) r->Move(TextUnit_Character, (int)start, &moved);
        if (len > 0) r->MoveEndpointByUnit(TextPatternRangeEndpoint_End, TextUnit_Character, (int)len, &moved);
        BSTR b = nullptr;
        if (SUCCEEDED(r->GetText(-1, &b))) {
            auto got = bstrToU16(b);
            SysFreeString(b);
            if (got == expected) return r;
        }
        if (expected.empty()) return nullptr;
        // Some providers count characters differently (CRLF, graphemes): search near the expected position.
        ComPtr<IUIAutomationTextRange> search;
        if (FAILED(doc->Clone(&search))) return nullptr;
        if (start > 40) search->MoveEndpointByUnit(TextPatternRangeEndpoint_Start, TextUnit_Character, (int)start - 40, &moved);
        BSTR needle = SysAllocStringLen(reinterpret_cast<const wchar_t*>(expected.data()), (UINT)expected.size());
        ComPtr<IUIAutomationTextRange> found;
        search->FindText(needle, FALSE, FALSE, &found);
        SysFreeString(needle);
        return found;
    }
};

UiaService::UiaService(HWND notify, UINT msgBase) : notify_(notify), msgBase_(msgBase) {}

UiaService::~UiaService() { stop(); }

void UiaService::start() {
    if (thread_.joinable()) return;
    stop_ = false;
    thread_ = std::thread([this] { run(); });
}

void UiaService::stop() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void UiaService::setIgnoredApps(std::vector<std::wstring> apps) {
    for (auto& a : apps) for (auto& c : a) c = (wchar_t)towlower(c);
    std::lock_guard<std::mutex> lk(mu_);
    ignoredApps_ = std::move(apps);
}

void UiaService::requestApply(uint64_t token, uint64_t fieldId, std::u16string expectedText, std::vector<Edit> edits) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        Command c{Command::Apply};
        c.token = token;
        c.fieldId = fieldId;
        c.expectedText = std::move(expectedText);
        c.edits = std::move(edits);
        commands_.push_back(std::move(c));
    }
    cv_.notify_one();
}

void UiaService::requestSelection(uint64_t token, uint64_t fieldId) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        Command c{Command::Selection};
        c.token = token;
        c.fieldId = fieldId;
        commands_.push_back(std::move(c));
    }
    cv_.notify_one();
}

uint64_t UiaService::setUnderlines(uint64_t fieldId, std::u16string text, std::vector<std::pair<size_t, size_t>> ranges) {
    uint64_t gen;
    {
        std::lock_guard<std::mutex> lk(mu_);
        gen = ++underline_.generation;
        underline_.fieldId = fieldId;
        underline_.text = std::move(text);
        underline_.ranges = std::move(ranges);
        underlineWake_ = true;
    }
    cv_.notify_one();
    return gen;
}

void UiaService::requestRefresh() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        forceRefresh_ = true;
    }
    cv_.notify_one();
}

void UiaService::run() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Impl impl;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&impl.uia))) &&
        FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&impl.uia)))) {
        log("UIA: CoCreateInstance failed");
        CoUninitialize();
        return;
    }
    // Keep cross-process calls from hanging the poll loop on frozen apps.
    ComPtr<IUIAutomation2> uia2;
    if (SUCCEEDED(impl.uia.As(&uia2))) {
        uia2->put_ConnectionTimeout(1000);
        uia2->put_TransactionTimeout(1000);
    }
    impl_ = &impl;

    for (;;) {
        Command cmd;
        bool haveCmd = false;
        {
            std::unique_lock<std::mutex> lk(mu_);
            cv_.wait_for(lk, std::chrono::milliseconds(kPollMs), [&] {
                return stop_ || !commands_.empty() || forceRefresh_ || underlineWake_;
            });
            underlineWake_ = false;
            if (stop_) break;
            if (!commands_.empty()) {
                cmd = std::move(commands_.front());
                commands_.pop_front();
                haveCmd = true;
            }
            if (forceRefresh_) {
                forceRefresh_ = false;
                lastValid_ = false;
            }
        }
        if (haveCmd) execute(cmd);
        poll();
    }
    impl_ = nullptr;
    impl.uia.Reset();
    CoUninitialize();
}

void UiaService::poll() {
    std::vector<std::wstring> ignored;
    {
        std::lock_guard<std::mutex> lk(mu_);
        ignored = ignoredApps_;
    }
    UnderlineRequest ul;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (underline_.generation != underlineGen_ || !underline_.ranges.empty()) ul = underline_;
        else ul.generation = underline_.generation;
    }
    Impl::Focused f;
    std::wstring process;
    if (!impl_->getFocused(f, ignored, &process)) {
        // Focus moved to our own popup? Keep the previous field.
        HWND fg = GetForegroundWindow();
        DWORD fgPid = 0;
        GetWindowThreadProcessId(fg, &fgPid);
        if (fgPid == GetCurrentProcessId()) return;
        underlineRects_.clear();
        if (lastValid_ && last_.fieldId != 0) {
            last_ = FieldSnapshot{};
            PostMessageW(notify_, msgBase_ + 0, 0, 0);
        }
        lastValid_ = true;
        return;
    }
    auto snap = std::make_unique<FieldSnapshot>();
    snap->fieldId = f.id;
    snap->hwnd = f.hwnd;
    snap->pid = f.pid;
    snap->process = process;
    snap->hasTextPattern = f.text != nullptr;
    if (!impl_->readText(f, maxTextLength_, snap->text, snap->tooLong)) return;
    RECT fr{};
    if (SUCCEEDED(f.el->get_CurrentBoundingRectangle(&fr))) snap->fieldRect = fr;
    snap->hasCaret = impl_->caretRect(f, snap->caretRect);

    bool changed = !lastValid_ || last_.fieldId != snap->fieldId || last_.text != snap->text ||
                   memcmp(&last_.fieldRect, &snap->fieldRect, sizeof(RECT)) != 0 ||
                   memcmp(&last_.caretRect, &snap->caretRect, sizeof(RECT)) != 0 || last_.hasCaret != snap->hasCaret;

    // Underlines: recompute when the request or the field changed, and about
    // once a second otherwise, to follow scrolling inside the field.
    const bool requestChanged = ul.generation != underlineGen_;
    ++underlineTick_;
    if (requestChanged || changed || (!ul.ranges.empty() && underlineTick_ % 5 == 0)) {
        std::vector<RECT> rects;
        std::vector<size_t> index;
        if (!ul.ranges.empty() && ul.fieldId == snap->fieldId && ul.text == snap->text)
            rects = impl_->underlineRects(f, ul.text, ul.ranges, snap->fieldRect, index);
        if (requestChanged || !sameRects(rects, underlineRects_)) {
            underlineGen_ = ul.generation;
            underlineRects_ = rects;
            auto msg = std::make_unique<UnderlineRects>();
            msg->generation = ul.generation;
            msg->fieldId = snap->fieldId;
            msg->rects = std::move(rects);
            msg->range = std::move(index);
            PostMessageW(notify_, msgBase_ + 3, 0, (LPARAM)msg.release());
        }
    }

    if (!changed) return;
    last_ = *snap;
    lastValid_ = true;
    PostMessageW(notify_, msgBase_ + 0, 0, (LPARAM)snap.release());
}

void UiaService::execute(const Command& c) {
    std::vector<std::wstring> ignored;
    {
        std::lock_guard<std::mutex> lk(mu_);
        ignored = ignoredApps_;
    }
    Impl::Focused f;
    bool have = impl_->getFocused(f, ignored, nullptr) && f.id == c.fieldId;

    if (c.kind == Command::Selection) {
        auto info = std::make_unique<SelectionInfo>();
        info->token = c.token;
        info->fieldId = c.fieldId;
        bool tooLong = false;
        if (have && impl_->readText(f, maxTextLength_ * 4, info->text, tooLong)) {
            info->ok = true;
            info->start = 0;
            info->length = info->text.size();
            if (f.text) {
                ComPtr<IUIAutomationTextRangeArray> sel;
                ComPtr<IUIAutomationTextRange> r, doc, pre;
                int count = 0;
                if (SUCCEEDED(f.text->GetSelection(&sel)) && sel && SUCCEEDED(sel->get_Length(&count)) && count > 0 &&
                    SUCCEEDED(sel->GetElement(0, &r)) && r) {
                    BSTR b = nullptr;
                    std::u16string selText;
                    if (SUCCEEDED(r->GetText(-1, &b))) {
                        selText = bstrToU16(b);
                        SysFreeString(b);
                    }
                    if (!selText.empty() && SUCCEEDED(f.text->get_DocumentRange(&doc)) && SUCCEEDED(doc->Clone(&pre))) {
                        pre->MoveEndpointByRange(TextPatternRangeEndpoint_End, r.Get(), TextPatternRangeEndpoint_Start);
                        BSTR pb = nullptr;
                        if (SUCCEEDED(pre->GetText(-1, &pb))) {
                            size_t start = SysStringLen(pb);
                            SysFreeString(pb);
                            if (start + selText.size() <= info->text.size() &&
                                info->text.compare(start, selText.size(), selText) == 0) {
                                info->start = start;
                                info->length = selText.size();
                            } else {
                                auto pos = info->text.find(selText);
                                if (pos != std::u16string::npos) {
                                    info->start = pos;
                                    info->length = selText.size();
                                }
                            }
                        }
                    }
                }
            }
        }
        PostMessageW(notify_, msgBase_ + 2, 0, (LPARAM)info.release());
        return;
    }

    // Apply
    auto res = std::make_unique<ApplyResult>();
    res->token = c.token;
    res->fieldId = c.fieldId;
    auto finish = [&](bool ok, const char* err) {
        res->ok = ok;
        if (err) res->error = err;
        if (!ok) log("apply failed: %s", err ? err : "?");
        PostMessageW(notify_, msgBase_ + 1, 0, (LPARAM)res.release());
        lastValid_ = false;   // force a fresh snapshot
    };
    if (!have) return finish(false, "field lost focus");

    std::u16string current;
    bool tooLong = false;
    if (!impl_->readText(f, maxTextLength_ * 4, current, tooLong)) return finish(false, "cannot read field");
    if (current != c.expectedText) return finish(false, "text changed since check");

    waitModifiersReleased();

    if (!f.text) {
        // No TextPattern: replace the whole value (no per-edit undo, but works for simple fields).
        if (!f.value) return finish(false, "field is not writable");
        std::u16string next = current;
        for (auto& e : c.edits) next.replace(e.start, e.length, e.replacement);
        BSTR b = SysAllocStringLen(reinterpret_cast<const wchar_t*>(next.data()), (UINT)next.size());
        HRESULT hr = f.value->SetValue(b);
        SysFreeString(b);
        return finish(SUCCEEDED(hr), SUCCEEDED(hr) ? nullptr : "SetValue failed");
    }

    std::u16string expected = current;
    for (auto& e : c.edits) {
        std::u16string original = expected.substr(e.start, e.length);
        auto range = impl_->locate(f, e.start, e.length, original);
        if (!range) return finish(false, "cannot locate text range");
        if (FAILED(range->Select())) return finish(false, "cannot select range");
        if (e.replacement.empty()) pressDelete();
        else typeText(e.replacement);
        expected.replace(e.start, e.length, e.replacement);

        // Wait until the app has processed the input before touching the next range.
        auto t0 = std::chrono::steady_clock::now();
        std::u16string now;
        for (;;) {
            Sleep(20);
            if (impl_->readText(f, maxTextLength_ * 4, now, tooLong) && now == expected) break;
            if (std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds(1500)) {
                // Some apps normalise text (e.g. smart quotes); accept and stop here.
                return finish(c.edits.size() == 1, "field did not reach expected text");
            }
        }
    }
    finish(true, nullptr);
}

} // namespace gk::win
