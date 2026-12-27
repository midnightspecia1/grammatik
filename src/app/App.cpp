#include "app/App.h"
#include "app/resource.h"

#include "core/HardwareProbe.h"
#include "core/ModelCatalog.h"
#include "core/Utf.h"
#include "platform/win/WinUtil.h"

#include <shellapi.h>
#include <windowsx.h>
#include <urlmon.h>

#include <algorithm>
#include <filesystem>
#include <thread>

#pragma comment(lib, "urlmon.lib")

namespace gk {

using namespace gk::win;
namespace fs = std::filesystem;

namespace {
constexpr wchar_t kWndClass[] = L"GrammatikMain";

enum MenuId : UINT {
    MenuEnabled = 100,
    MenuExit,
    MenuOpenConfig,
    MenuReloadConfig,
    MenuOpenModels,
    MenuUnload,
    MenuStyleBase = 200,     // + style index
    MenuModelBase = 300,     // + local model index
    MenuDownloadBase = 400,  // + catalog index
};

struct DownloadResult {
    bool ok;
    std::string modelId;
    std::wstring path;
};

bool isBlank(const std::u16string& s) {
    for (char16_t c : s) if (!isSpace(c)) return false;
    return true;
}

std::vector<fs::path> listModels(const std::wstring& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir, ec)) {
        if (!e.is_regular_file()) continue;
        auto ext = e.path().extension().wstring();
        for (auto& c : ext) c = (wchar_t)towlower(c);
        auto name = e.path().filename().wstring();
        if (ext == L".gguf" && name.rfind(L"mtp-", 0) != 0) out.push_back(e.path());
    }
    std::sort(out.begin(), out.end());
    return out;
}
} // namespace

bool App::init(HINSTANCE inst) {
    inst_ = inst;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    loadConfig();
    logInit(cfg_.verboseLog);
    LlmEngine::setVerbose(cfg_.verboseLog);
    log("Grammatik starting, config %s", wToUtf8(cfgPath_).c_str());

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.lpszClassName = kWndClass;
    RegisterClassExW(&wc);
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, kWndClass, L"Grammatik", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, this);
    if (!hwnd_) return false;

    appIcon_ = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                 GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    if (!appIcon_) appIcon_ = makeLogoIcon(GetSystemMetrics(SM_CXSMICON));
    tray_.create(hwnd_, MsgTray, appIcon_, L"Grammatik");

    badge_.create(inst, [this] {
        if (popup_.visible()) hidePopup(); else showPopup();
    });
    underlines_.create(inst);
    popup_.create(inst, [this](int i) {
        if (rewrite_.active) return;
        auto rows = popupSuggestions();   // popup rows -> session indices
        if (i < 0 || (size_t)i >= rows.size()) return;
        session_.select(rows[(size_t)i]);
        applyCurrent();
    });

    hotkeys_ = std::make_unique<Hotkeys>(hwnd_);
    clicks_ = std::make_unique<ClickWatcher>(hwnd_, MsgClick);
    worker_ = std::make_unique<Worker>([this](std::unique_ptr<WorkerEvent> ev) {
        PostMessageW(hwnd_, MsgWorker, 0, (LPARAM)ev.release());
    });
    uia_ = std::make_unique<UiaService>(hwnd_, MsgUia);
    applyConfig();
    uia_->start();
    SetTimer(hwnd_, TimerIdle, 30'000, nullptr);

    if (firstRun_) {
        tray_.balloon(L"Grammatik is running",
                      L"Start typing in any app. " + hotkeyLabel(cfg_.hotkeys.showSuggestions) + L" shows suggestions, " +
                          hotkeyLabel(cfg_.hotkeys.applyAll) + L" applies all.");
    }
    if (resolveModelPath().empty()) {
        auto hw = probeHardware();
        auto* m = findModelById(recommendModelId(hw));
        tray_.balloon(L"No model found",
                      L"Right-click the tray icon \x2192 Model \x2192 Download " + utf8ToW(m ? m->displayName : "a model") +
                          L", or put a .gguf file into " + modelsDir(),
                      true);
        modelErrorShown_ = true;
    }
    return true;
}

int App::run() {
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    clicks_.reset();
    uia_.reset();
    worker_.reset();
    hotkeys_.reset();
    tray_.destroy();
    return 0;
}

// ---------------------------------------------------------------- config

void App::loadConfig() {
    cfgPath_ = appDataDir() + L"\\config.json";
    bool existed = false;
    cfg_ = Config::load(wToUtf8(cfgPath_), &existed);
    if (!existed) {
        firstRun_ = true;
        cfg_.save(wToUtf8(cfgPath_));
    }
}

void App::applyConfig() {
    hotkeys_->clear();
    hotkeys_->set(HkShow, cfg_.hotkeys.showSuggestions);
    hotkeys_->set(HkApplyAll, cfg_.hotkeys.applyAll);
    hotkeys_->set(HkApplyCurrent, cfg_.hotkeys.applyCurrent);
    hotkeys_->set(HkSkip, cfg_.hotkeys.skipCurrent);
    hotkeys_->set(HkRewrite, cfg_.hotkeys.rewrite);
    hotkeys_->set(HkEscape, "Esc");
    hotkeys_->enable(HkShow, cfg_.enabled);
    hotkeys_->enable(HkRewrite, cfg_.enabled);
    updateActionHotkeys();

    std::vector<std::wstring> ignored;
    for (auto& a : cfg_.ignoredApps) ignored.push_back(utf8ToW(a));
    uia_->setIgnoredApps(ignored);
    uia_->setMaxTextLength(cfg_.maxTextLength);
    badge_.setScale((float)cfg_.badgeScale);
    if (badge_.visible()) refreshBadge();

    EngineParams ep;
    ep.modelPath = wToUtf8(resolveModelPath());
    ep.nGpuLayers = cfg_.gpuLayers;
    ep.nCtx = cfg_.contextSize;
    ep.nThreads = cfg_.threads;
    worker_->setModel(ep);
    tray_.setTip(cfg_.enabled ? L"Grammatik" : L"Grammatik (paused)");
}

std::wstring App::modelsDir() const {
    if (!cfg_.modelsDir.empty()) return utf8ToW(cfg_.modelsDir);
    std::wstring exe = exeDir();
    for (auto rel : {L"\\models", L"\\..\\models", L"\\..\\..\\models"}) {
        std::error_code ec;
        fs::path p = fs::weakly_canonical(fs::path(exe + rel), ec);
        if (!ec && fs::is_directory(p, ec)) return p.wstring();
    }
    std::wstring d = exe + L"\\models";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

std::wstring App::resolveModelPath() const {
    std::error_code ec;
    if (!cfg_.modelFile.empty()) {
        fs::path p(utf8ToW(cfg_.modelFile));
        if (p.is_absolute() && fs::exists(p, ec)) return p.wstring();
        fs::path q = fs::path(modelsDir()) / p;
        if (fs::exists(q, ec)) return q.wstring();
    }
    auto local = listModels(modelsDir());
    if (local.empty()) return {};
    // prefer the catalog order (default tier first)
    for (auto& m : modelCatalog())
        for (auto& p : local)
            if (p.filename().string() == m.fileName) return p.wstring();
    return local.front().wstring();
}

// ---------------------------------------------------------------- window proc

LRESULT CALLBACK App::wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    auto* self = (App*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (self && self->hwnd_) return self->handle(m, w, l);
    return DefWindowProcW(h, m, w, l);
}

LRESULT App::handle(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case MsgUia + 0: onSnapshot(std::unique_ptr<FieldSnapshot>((FieldSnapshot*)l)); return 0;
        case MsgUia + 1: onApplyResult(std::unique_ptr<ApplyResult>((ApplyResult*)l)); return 0;
        case MsgUia + 2: onSelection(std::unique_ptr<SelectionInfo>((SelectionInfo*)l)); return 0;
        case MsgUia + 3: onUnderlineRects(std::unique_ptr<UnderlineRects>((UnderlineRects*)l)); return 0;
        case MsgWorker: onWorker(std::unique_ptr<WorkerEvent>((WorkerEvent*)l)); return 0;
        case WM_HOTKEY: onHotkey((int)w); return 0;
        case MsgClick: onClick({GET_X_LPARAM(l), GET_Y_LPARAM(l)}); return 0;
        case WM_TIMER:
            if (w == TimerDebounce) onDebounce();
            else if (w == TimerIdle) onIdleTimer();
            return 0;
        case MsgTray:
            if (LOWORD(l) == WM_RBUTTONUP || LOWORD(l) == WM_CONTEXTMENU || LOWORD(l) == WM_LBUTTONUP) showTrayMenu();
            return 0;
        case MsgDownload: {
            std::unique_ptr<DownloadResult> r((DownloadResult*)l);
            downloading_ = false;
            auto* info = findModelById(r->modelId);
            std::wstring name = utf8ToW(info ? info->displayName : r->modelId);
            if (r->ok) {
                tray_.balloon(L"Model downloaded", name + L" is ready.");
                cfg_.modelFile = info ? info->fileName : "";
                cfg_.save(wToUtf8(cfgPath_));
                modelErrorShown_ = false;
                applyConfig();
            } else {
                tray_.balloon(L"Download failed", name + L": check your internet connection.", true);
            }
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd_, m, w, l);
}

// ---------------------------------------------------------------- field tracking

RECT App::badgeAnchor() const {
    const FieldSnapshot& f = *field_;
    float scale = dpiScaleAt({f.fieldRect.right, f.fieldRect.bottom});
    int badge = badge_.outerSize(scale), logo = badge_.logoSize(scale);
    int gap = (int)(6 * scale), inset = (int)(4 * scale);
    RECT a{};
    // The badge sits at the right edge of the field, on the line where the caret is.
    a.right = f.fieldRect.right - badge - gap - inset;
    if (f.hasCaret && f.caretRect.bottom > f.caretRect.top && f.caretRect.top >= f.fieldRect.top - 2 &&
        f.caretRect.bottom <= f.fieldRect.bottom + 2) {
        a.top = f.caretRect.top;
        a.bottom = f.caretRect.bottom;
    } else {
        a.bottom = f.fieldRect.bottom - inset;
        a.top = a.bottom - logo;
    }
    a.left = a.right - 1;
    return a;
}

bool App::sessionMatchesField() const {
    return field_ && sessionValid_ && sessionFieldId_ == field_->fieldId;
}

void App::onSnapshot(std::unique_ptr<FieldSnapshot> snap) {
    if (!snap) {
        field_.reset();
        KillTimer(hwnd_, TimerDebounce);
        badge_.hide();
        hidePopup();
        rewrite_ = RewriteState{};
        updateActionHotkeys();
        updateUnderlines();
        return;
    }
    const bool newField = !field_ || field_->fieldId != snap->fieldId;
    if (cfg_.verboseLog && (newField || field_->text != snap->text))
        log("field %s id=%llx len=%zu caret=%d rect=(%ld,%ld,%ld,%ld) text=\"%s\"", wToUtf8(snap->process).c_str(),
            (unsigned long long)snap->fieldId, snap->text.size(), (int)snap->hasCaret, snap->fieldRect.left,
            snap->fieldRect.top, snap->fieldRect.right, snap->fieldRect.bottom, toUtf8(snap->text.substr(0, 80)).c_str());
    const bool textChanged = newField || field_->text != snap->text;
    field_ = std::move(*snap);

    if (!cfg_.enabled) {
        badge_.hide();
        updateUnderlines();
        return;
    }
    if (newField) {
        sessionValid_ = false;
        checking_ = false;
        rewrite_ = RewriteState{};
        hidePopup();
    }
    if (textChanged && applyInFlight_ == 0) {
        if (sessionMatchesField() && field_->text == session_.text()) {
            // our own edit landed: keep the session
        } else {
            sessionValid_ = false;
            if (rewrite_.active && !rewrite_.busy) {
                rewrite_ = RewriteState{};
                hidePopup();
            }
            if (!field_->tooLong && !isBlank(field_->text)) {
                checking_ = true;
                SetTimer(hwnd_, TimerDebounce, (UINT)cfg_.debounceMs, nullptr);
            } else {
                checking_ = false;
                KillTimer(hwnd_, TimerDebounce);
            }
        }
    }
    refreshBadge();
    if (popup_.visible()) refreshPopup();
    updateActionHotkeys();
}

void App::onDebounce() {
    KillTimer(hwnd_, TimerDebounce);
    if (!field_ || !cfg_.enabled || field_->tooLong || isBlank(field_->text)) return;
    if (resolveModelPath().empty()) {
        checking_ = false;
        lastError_ = "no model";
        refreshBadge();
        return;
    }
    worker_->requestCheck(field_->fieldId, field_->text);
}

void App::onWorker(std::unique_ptr<WorkerEvent> ev) {
    switch (ev->type) {
        case WorkerEvent::ModelLoading:
            modelLoading_ = true;
            tray_.setTip(L"Grammatik \x2014 loading model\x2026");
            break;
        case WorkerEvent::ModelLoaded:
            modelLoading_ = false;
            tray_.setTip(L"Grammatik \x2014 " + utf8ToW(ev->message));
            log("model loaded: %s", ev->message.c_str());
            break;
        case WorkerEvent::ModelUnloaded:
            tray_.setTip(L"Grammatik \x2014 model unloaded (idle)");
            break;
        case WorkerEvent::ModelLoadFailed:
            modelLoading_ = false;
            checking_ = false;
            lastError_ = ev->message;
            log("model load failed: %s", ev->message.c_str());
            if (!modelErrorShown_) {
                tray_.balloon(L"Cannot load model", utf8ToW(ev->message), true);
                modelErrorShown_ = true;
            }
            rewrite_.busy = false;
            rewrite_.error = ev->message;
            refreshBadge();
            if (popup_.visible()) refreshPopup();
            break;
        case WorkerEvent::CheckDone: {
            if (!field_ || ev->fieldId != field_->fieldId || ev->text != field_->text) break;  // stale
            checking_ = false;
            if (!ev->check.ok) {
                lastError_ = ev->check.error;
                log("check failed: %s", ev->check.error.c_str());
            } else {
                lastError_.clear();
                if (focus_) hidePopup();
                session_ = SuggestionSession(ev->text, std::move(ev->check.suggestions));
                sessionFieldId_ = ev->fieldId;
                sessionValid_ = true;
                log("check: %d chunks (%d cached), %zu suggestions, %.0f ms", ev->check.chunksTotal,
                    ev->check.chunksFromCache, session_.pendingCount(), ev->check.ms);
            }
            refreshBadge();
            if (popup_.visible() && !rewrite_.active) refreshPopup();
            updateActionHotkeys();
            break;
        }
        case WorkerEvent::RewriteDone: {
            if (!rewrite_.active || ev->fieldId != rewrite_.fieldId || ev->style != rewrite_.style) break;
            rewrite_.busy = false;
            if (ev->rewrite.ok) {
                rewrite_.result = ev->rewrite.text;
                rewrite_.error.clear();
            } else {
                rewrite_.error = ev->rewrite.error;
            }
            refreshPopup();
            updateActionHotkeys();
            break;
        }
    }
}

// ---------------------------------------------------------------- UI state

void App::refreshBadge() {
    updateUnderlines();
    if (!field_ || !cfg_.enabled || isBlank(field_->text)) {
        badge_.hide();
        return;
    }
    BadgeState st;
    int count = 0;
    if (checking_ || modelLoading_) st = BadgeState::Checking;
    else if (sessionMatchesField() && field_->text == session_.text()) {
        count = (int)session_.pendingCount();
        st = count ? BadgeState::Issues : BadgeState::Clean;
    } else if (!lastError_.empty()) st = BadgeState::Error;
    else if (field_->tooLong) st = BadgeState::Error;
    else st = BadgeState::Checking;
    badge_.show(badgeAnchor(), st, count);
}

// Sends the pending suggestions' ranges to the UIA thread, which reports back
// where they are on screen (onUnderlineRects). Only while the field still holds
// exactly the text the suggestions were computed for.
void App::updateUnderlines() {
    std::vector<std::pair<size_t, size_t>> ranges;
    std::vector<size_t> suggestion;
    const bool on = cfg_.enabled && cfg_.underlines && field_ && field_->hasTextPattern && sessionMatchesField() &&
                    field_->text == session_.text();
    if (on) {
        const auto& text = session_.text();
        const auto& items = session_.suggestions();
        for (size_t i = 0; i < items.size() && ranges.size() < 50; ++i) {
            if (!session_.isPending(i)) continue;
            size_t s = std::min(items[i].edit.start, text.size());
            size_t e = std::min(s + items[i].edit.length, text.size());
            while (s < e && isSpace(text[s])) ++s;
            while (e > s && isSpace(text[e - 1])) --e;
            if (s == e) {
                // Pure insertion (e.g. a missing comma) or a whitespace fix:
                // underline the word just before it, or else the one after.
                if (s > 0 && !isSpace(text[s - 1])) {
                    e = s;
                    while (s > 0 && !isSpace(text[s - 1])) --s;
                } else {
                    while (s < text.size() && isSpace(text[s])) ++s;
                    e = s;
                    while (e < text.size() && !isSpace(text[e])) ++e;
                }
                if (s == e) continue;
            }
            ranges.emplace_back(s, e - s);
            suggestion.push_back(i);
        }
    }
    if (ranges.empty()) {
        underlines_.hide();
        underlineRects_.clear();
        underlineRange_.clear();
        updateClickWatcher();
    }
    const uint64_t fieldId = ranges.empty() ? 0 : field_->fieldId;
    if (fieldId == underline_.fieldId && ranges == underline_.ranges &&
        (ranges.empty() || underline_.text == session_.text()))
        return;
    underline_.fieldId = fieldId;
    underline_.ranges = ranges;
    underline_.suggestion = std::move(suggestion);
    // positions of the previous request no longer apply
    underlineRects_.clear();
    underlineRange_.clear();
    updateClickWatcher();
    underline_.text = ranges.empty() ? std::u16string() : session_.text();
    underline_.generation = uia_->setUnderlines(fieldId, underline_.text, std::move(ranges));
}

void App::onUnderlineRects(std::unique_ptr<UnderlineRects> r) {
    if (r->generation != underline_.generation) return;   // superseded request
    if (underline_.ranges.empty() || !field_ || r->fieldId != field_->fieldId || r->fieldId != underline_.fieldId) {
        underlines_.hide();
        underlineRects_.clear();
        underlineRange_.clear();
    } else {
        underlines_.show(r->rects);
        underlineRects_ = std::move(r->rects);
        underlineRange_ = std::move(r->range);
    }
    updateClickWatcher();
}

// The mouse hook is installed only while there is something to click:
// underlines on screen, or a single-suggestion popup to close on a click elsewhere.
void App::updateClickWatcher() {
    if (!clicks_) return;
    const bool want = cfg_.enabled && (!underlineRects_.empty() || (focus_ && popup_.visible()));
    if (want) clicks_->start();
    else clicks_->stop();
}

// A click anywhere on screen. The click itself has already gone to the app
// below (the underline layer is click-through), so the caret moves there too.
void App::onClick(POINT pt) {
    RECT pr = popup_.rect(), br = badge_.rect();
    if ((popup_.visible() && PtInRect(&pr, pt)) || (badge_.visible() && PtInRect(&br, pt))) return;
    for (size_t i = 0; i < underlineRects_.size() && i < underlineRange_.size(); ++i) {
        RECT r = underlineRects_[i];
        InflateRect(&r, 1, 2);
        if (!PtInRect(&r, pt) || underlineRange_[i] >= underline_.suggestion.size()) continue;
        size_t s = underline_.suggestion[underlineRange_[i]];
        if (!sessionMatchesField() || field_->text != session_.text() || !session_.isPending(s)) return;
        rewrite_ = RewriteState{};
        focus_ = s;
        session_.select(s);
        popup_.show(underlineRects_[i], buildPopupModel(), true);
        updateActionHotkeys();
        updateClickWatcher();
        return;
    }
    if (focus_ && popup_.visible()) hidePopup();
}

// Session indices of the suggestions the popup lists, in row order.
std::vector<size_t> App::popupSuggestions() const {
    std::vector<size_t> rows;
    if (focus_) {
        if (session_.isPending(*focus_)) rows.push_back(*focus_);
        return rows;
    }
    for (size_t i = 0; i < session_.suggestions().size(); ++i)
        if (session_.isPending(i)) rows.push_back(i);
    return rows;
}

PopupModel App::buildPopupModel() const {
    PopupModel m;
    const auto& hk = cfg_.hotkeys;
    if (rewrite_.active) {
        m.mode = PopupModel::Rewrite;
        m.title = L"Rewrite \x00B7 " + utf8ToW(styleDisplayName(rewrite_.style));
        m.busy = rewrite_.busy;
        if (rewrite_.busy) {
            m.mode = PopupModel::Message;
            m.body = modelLoading_ ? L"Loading model\x2026" : L"Rewriting\x2026";
        } else if (!rewrite_.error.empty()) {
            m.mode = PopupModel::Message;
            m.body = L"Error: " + utf8ToW(rewrite_.error);
        } else {
            m.body = toW(rewrite_.result);
            m.hints.push_back(hotkeyLabel(hk.applyAll) + L"  replace text");
        }
        m.hints.push_back(hotkeyLabel(hk.rewrite) + L"  next style   \x00B7   Esc  close");
        return m;
    }
    if (!field_) {
        m.body = L"Click into a text field.";
        return m;
    }
    if (field_->tooLong) {
        m.title = L"Grammatik";
        m.body = L"Text is too long for automatic checking (limit " + std::to_wstring(cfg_.maxTextLength) +
                 L" characters). Select a part and use Rewrite.";
        return m;
    }
    if (checking_ || modelLoading_ || !sessionMatchesField() || field_->text != session_.text()) {
        m.title = L"Grammatik";
        m.busy = true;
        if (!lastError_.empty() && !checking_) {
            m.busy = false;
            m.body = L"Error: " + utf8ToW(lastError_);
        } else {
            m.body = modelLoading_ ? L"Loading model\x2026" : L"Checking\x2026";
        }
        m.hints.push_back(hotkeyLabel(hk.rewrite) + L"  rewrite (" + utf8ToW(cfg_.rewriteStyle) + L")");
        return m;
    }
    size_t pending = session_.pendingCount();
    if (pending == 0) {
        m.title = L"Looks good";
        m.body = L"No issues found.";
        m.hints.push_back(hotkeyLabel(hk.rewrite) + L"  rewrite (" + utf8ToW(cfg_.rewriteStyle) + L")");
        return m;
    }
    m.mode = PopupModel::Suggestions;
    auto cur = session_.currentIndex();
    const auto& items = session_.suggestions();
    if (focus_ && session_.isPending(*focus_)) {
        const auto& s = items[*focus_];
        m.title = utf8ToW(kindName(s.kind));
        PopupItem it;
        it.original = toW(s.original);
        it.replacement = toW(s.edit.replacement);
        it.kind = m.title;
        it.current = true;
        m.items.push_back(std::move(it));
        m.hints.push_back(L"Click or " + hotkeyLabel(hk.applyCurrent) + L"  apply   \x00B7   " + hotkeyLabel(hk.skipCurrent) +
                          L"  skip   \x00B7   Esc  close");
        return m;
    }
    m.title = std::to_wstring(pending) + (pending == 1 ? L" suggestion" : L" suggestions");
    for (size_t i : popupSuggestions()) {
        PopupItem it;
        it.original = toW(items[i].original);
        it.replacement = toW(items[i].edit.replacement);
        it.kind = utf8ToW(kindName(items[i].kind));
        it.current = cur && *cur == i;
        m.items.push_back(std::move(it));
    }
    m.hints.push_back(hotkeyLabel(hk.applyAll) + L"  apply all   \x00B7   " + hotkeyLabel(hk.applyCurrent) + L"  apply   \x00B7   " +
                      hotkeyLabel(hk.skipCurrent) + L"  skip");
    m.hints.push_back(hotkeyLabel(hk.rewrite) + L"  rewrite   \x00B7   Esc  close");
    return m;
}

void App::refreshPopup() {
    if (!popup_.visible()) return;
    if (!field_) {
        hidePopup();
        return;
    }
    // a single-suggestion popup lives only as long as its suggestion
    if (focus_ && (rewrite_.active || !sessionMatchesField() || field_->text != session_.text() ||
                   !session_.isPending(*focus_))) {
        hidePopup();
        return;
    }
    popup_.update(buildPopupModel());
}

void App::showPopup() {
    if (!field_) return;
    focus_.reset();
    if (!badge_.visible()) refreshBadge();
    RECT a = badge_.visible() ? badge_.rect() : badgeAnchor();
    popup_.show(a, buildPopupModel());
    // the popup maps clicks to visible items; translate to session indices
    updateActionHotkeys();
}

void App::hidePopup() {
    popup_.hide();
    focus_.reset();
    updateActionHotkeys();
    updateClickWatcher();
}

void App::updateActionHotkeys() {
    if (!hotkeys_) return;
    const bool on = cfg_.enabled && field_;
    const bool suggestions = on && sessionMatchesField() && session_.pendingCount() > 0 && field_->text == session_.text();
    const bool rewriteReady = on && rewrite_.active && !rewrite_.busy && !rewrite_.result.empty();
    hotkeys_->enable(HkApplyAll, suggestions || rewriteReady);
    hotkeys_->enable(HkApplyCurrent, suggestions && !rewrite_.active);
    hotkeys_->enable(HkSkip, suggestions && !rewrite_.active);
    hotkeys_->enable(HkEscape, popup_.visible());
}

// ---------------------------------------------------------------- actions

void App::onHotkey(int id) {
    if (!cfg_.enabled) return;
    switch (id) {
        case HkShow:
            if (popup_.visible()) hidePopup();
            else {
                if (field_ && !sessionMatchesField() && !checking_ && !isBlank(field_->text)) {
                    checking_ = true;
                    onDebounce();
                }
                showPopup();
            }
            break;
        case HkApplyAll: applyAll(); break;
        case HkApplyCurrent: applyCurrent(); break;
        case HkSkip: skipCurrent(); break;
        case HkRewrite: startRewrite(rewrite_.active); break;
        case HkEscape:
            hidePopup();
            rewrite_ = RewriteState{};
            break;
    }
}

void App::sendEdits(std::vector<Edit> edits, const std::u16string& textBefore) {
    if (edits.empty() || !field_) return;
    ++applyInFlight_;
    uia_->requestApply(nextToken_++, field_->fieldId, textBefore, std::move(edits));
}

void App::applyAll() {
    if (rewrite_.active) {
        if (rewrite_.busy || rewrite_.result.empty() || !field_ || field_->fieldId != rewrite_.fieldId) return;
        if (field_->text != rewrite_.fieldText) {
            rewrite_.error = "text changed, rewrite again";
            refreshPopup();
            return;
        }
        Edit e{rewrite_.start, rewrite_.length, rewrite_.result};
        std::u16string after = rewrite_.fieldText;
        after.replace(e.start, e.length, e.replacement);
        sendEdits({e}, rewrite_.fieldText);
        // the new text is what we expect to see next; treat it as clean
        session_ = SuggestionSession(after, {});
        sessionFieldId_ = field_->fieldId;
        sessionValid_ = true;
        rewrite_ = RewriteState{};
        hidePopup();
        return;
    }
    if (!sessionMatchesField() || field_->text != session_.text()) return;
    std::u16string before = session_.text();
    auto edits = session_.acceptAll();
    sendEdits(std::move(edits), before);
    hidePopup();
    refreshBadge();
}

void App::applyCurrent() {
    if (!sessionMatchesField() || field_->text != session_.text()) return;
    std::u16string before = session_.text();
    if (focus_) session_.select(*focus_);
    auto e = session_.acceptCurrent();
    if (!e) return;
    sendEdits({*e}, before);
    refreshBadge();
    if (session_.pendingCount() == 0 || focus_) hidePopup();
    else refreshPopup();
}

void App::skipCurrent() {
    if (!sessionMatchesField()) return;
    if (focus_) session_.select(*focus_);
    session_.skipCurrent();
    refreshBadge();
    if (session_.pendingCount() == 0 || focus_) hidePopup();
    else refreshPopup();
    updateActionHotkeys();
}

void App::startRewrite(bool nextStyle) {
    if (!field_) return;
    focus_.reset();
    RewriteStyle style = RewriteStyle::Clear;
    parseStyle(cfg_.rewriteStyle, style);
    if (nextStyle) {
        auto& all = allStyles();
        size_t i = std::find(all.begin(), all.end(), rewrite_.style) - all.begin();
        style = all[(i + 1) % all.size()];
        cfg_.rewriteStyle = styleId(style);
        cfg_.save(wToUtf8(cfgPath_));
    }
    RewriteState keep = rewrite_;
    rewrite_ = RewriteState{};
    rewrite_.active = true;
    rewrite_.busy = true;
    rewrite_.style = style;
    rewrite_.fieldId = field_->fieldId;
    if (nextStyle && keep.active && keep.fieldId == field_->fieldId && keep.fieldText == field_->text) {
        // same text/selection, just another style
        rewrite_.fieldText = keep.fieldText;
        rewrite_.start = keep.start;
        rewrite_.length = keep.length;
        worker_->requestRewrite(rewrite_.fieldId, rewrite_.fieldText, rewrite_.start, rewrite_.length, style);
    } else {
        uia_->requestSelection(nextToken_++, field_->fieldId);
    }
    if (popup_.visible()) refreshPopup(); else showPopup();
    updateActionHotkeys();
}

void App::onSelection(std::unique_ptr<SelectionInfo> s) {
    if (!rewrite_.active || !s->ok || s->fieldId != rewrite_.fieldId) {
        if (rewrite_.active) {
            rewrite_.busy = false;
            rewrite_.error = "cannot read the text field";
            refreshPopup();
        }
        return;
    }
    // trim whitespace from the range so the replacement keeps surrounding spacing
    size_t b = s->start, e = s->start + s->length;
    while (b < e && isSpace(s->text[b])) ++b;
    while (e > b && isSpace(s->text[e - 1])) --e;
    if (e == b) {
        rewrite_.busy = false;
        rewrite_.error = "nothing to rewrite";
        refreshPopup();
        return;
    }
    rewrite_.fieldText = s->text;
    rewrite_.start = b;
    rewrite_.length = e - b;
    worker_->requestRewrite(rewrite_.fieldId, rewrite_.fieldText, b, e - b, rewrite_.style);
}

void App::onApplyResult(std::unique_ptr<ApplyResult> r) {
    if (applyInFlight_ > 0) --applyInFlight_;
    if (!r->ok) {
        log("apply failed: %s", r->error.c_str());
        sessionValid_ = false;
        tray_.balloon(L"Could not apply the change", utf8ToW(r->error), true);
    }
    uia_->requestRefresh();
}

void App::onIdleTimer() {
    if (cfg_.idleUnloadMinutes <= 0 || !worker_->isLoaded() || worker_->isBusy()) return;
    auto idle = std::chrono::steady_clock::now() - worker_->lastUse();
    if (idle > std::chrono::minutes(cfg_.idleUnloadMinutes)) {
        log("unloading model after %d idle minutes", cfg_.idleUnloadMinutes);
        worker_->unload();
    }
}

// ---------------------------------------------------------------- tray

void App::showTrayMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | (cfg_.enabled ? MF_CHECKED : 0), MenuEnabled, L"Enabled");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    HMENU styles = CreatePopupMenu();
    auto& all = allStyles();
    for (size_t i = 0; i < all.size(); ++i)
        AppendMenuW(styles, MF_STRING | (cfg_.rewriteStyle == styleId(all[i]) ? MF_CHECKED : 0), MenuStyleBase + (UINT)i,
                    utf8ToW(styleDisplayName(all[i])).c_str());
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)styles, L"Rewrite style");

    HMENU models = CreatePopupMenu();
    auto local = listModels(modelsDir());
    std::wstring current = resolveModelPath();
    for (size_t i = 0; i < local.size() && i < 90; ++i) {
        std::wstring label = local[i].filename().wstring();
        if (auto* info = findModelByFile(local[i].filename().string())) label = utf8ToW(info->displayName) + L"  (" + label + L")";
        AppendMenuW(models, MF_STRING | (local[i].wstring() == current ? MF_CHECKED : 0), MenuModelBase + (UINT)i, label.c_str());
    }
    if (!local.empty()) AppendMenuW(models, MF_SEPARATOR, 0, nullptr);
    HMENU dl = CreatePopupMenu();
    auto& cat = modelCatalog();
    for (size_t i = 0; i < cat.size(); ++i) {
        bool have = false;
        for (auto& p : local) if (p.filename().string() == cat[i].fileName) have = true;
        wchar_t label[256];
        swprintf_s(label, L"%s \x2014 %.1f GB%s", utf8ToW(cat[i].displayName).c_str(), cat[i].sizeGb, have ? L" \x2713" : L"");
        AppendMenuW(dl, MF_STRING | ((have || downloading_) ? MF_GRAYED : 0), MenuDownloadBase + (UINT)i, label);
    }
    AppendMenuW(models, MF_POPUP, (UINT_PTR)dl, downloading_ ? L"Download (in progress\x2026)" : L"Download");
    AppendMenuW(models, MF_STRING, MenuOpenModels, L"Open models folder");
    AppendMenuW(models, MF_STRING | (worker_->isLoaded() ? 0 : MF_GRAYED), MenuUnload, L"Unload from memory now");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)models, L"Model");

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, MenuOpenConfig, L"Settings (config.json)");
    AppendMenuW(menu, MF_STRING, MenuReloadConfig, L"Reload settings");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, MenuExit, L"Exit");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    PostMessageW(hwnd_, WM_NULL, 0, 0);

    if (cmd == MenuEnabled) {
        cfg_.enabled = !cfg_.enabled;
        cfg_.save(wToUtf8(cfgPath_));
        if (!cfg_.enabled) {
            badge_.hide();
            hidePopup();
            worker_->cancelAll();
        }
        applyConfig();
        updateUnderlines();
        uia_->requestRefresh();
    } else if (cmd == MenuExit) {
        DestroyWindow(hwnd_);
    } else if (cmd == MenuOpenConfig) {
        ShellExecuteW(nullptr, L"open", L"notepad.exe", cfgPath_.c_str(), nullptr, SW_SHOWNORMAL);
    } else if (cmd == MenuReloadConfig) {
        loadConfig();
        applyConfig();
        updateUnderlines();
        uia_->requestRefresh();
    } else if (cmd == MenuOpenModels) {
        ShellExecuteW(nullptr, L"open", modelsDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (cmd == MenuUnload) {
        worker_->unload();
    } else if (cmd >= MenuStyleBase && cmd < MenuStyleBase + all.size()) {
        cfg_.rewriteStyle = styleId(all[cmd - MenuStyleBase]);
        cfg_.save(wToUtf8(cfgPath_));
    } else if (cmd >= MenuModelBase && cmd < MenuModelBase + local.size()) {
        cfg_.modelFile = local[cmd - MenuModelBase].filename().string();
        cfg_.save(wToUtf8(cfgPath_));
        modelErrorShown_ = false;
        applyConfig();
        sessionValid_ = false;
        uia_->requestRefresh();
    } else if (cmd >= MenuDownloadBase && cmd < MenuDownloadBase + cat.size()) {
        startDownload(cat[cmd - MenuDownloadBase].id);
    }
}

void App::startDownload(const std::string& modelId) {
    auto* m = findModelById(modelId);
    if (!m || downloading_) return;
    downloading_ = true;
    std::wstring dir = modelsDir();
    std::wstring url = utf8ToW(m->url);
    std::wstring dest = dir + L"\\" + utf8ToW(m->fileName);
    tray_.balloon(L"Downloading model", utf8ToW(m->displayName) + L" (" + std::to_wstring((int)(m->sizeGb * 1000)) +
                                            L" MB). You'll get a notification when it's done.");
    HWND hwnd = hwnd_;
    std::thread([hwnd, url, dest, modelId] {
        std::wstring tmp = dest + L".part";
        HRESULT hr = URLDownloadToFileW(nullptr, url.c_str(), tmp.c_str(), 0, nullptr);
        bool ok = SUCCEEDED(hr) && MoveFileExW(tmp.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING);
        if (!ok) DeleteFileW(tmp.c_str());
        PostMessageW(hwnd, MsgDownload, 0, (LPARAM) new DownloadResult{ok, modelId, dest});
    }).detach();
}

} // namespace gk
