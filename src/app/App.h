#pragma once
#include "app/Worker.h"
#include "core/Config.h"
#include "core/SuggestionSession.h"
#include "platform/win/ClickWatcher.h"
#include "platform/win/Hotkeys.h"
#include "platform/win/Overlay.h"
#include "platform/win/TrayIcon.h"
#include "platform/win/UiaService.h"

#include <windows.h>

#include <memory>
#include <optional>
#include <string>

namespace gk {

class App {
public:
    bool init(HINSTANCE inst);
    int run();

private:
    enum HotkeyId { HkShow = 1, HkApplyAll, HkApplyCurrent, HkSkip, HkRewrite, HkEscape };
    enum Msg : UINT {
        MsgUia = WM_APP + 10,        // +0 snapshot, +1 apply result, +2 selection, +3 underline rects
        MsgWorker = WM_APP + 20,
        MsgTray = WM_APP + 30,
        MsgDownload = WM_APP + 40,
        MsgClick = WM_APP + 50,      // lParam = screen point of a left click
    };
    enum TimerId : UINT_PTR { TimerDebounce = 1, TimerIdle = 2 };

    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT m, WPARAM w, LPARAM l);

    void loadConfig();
    void applyConfig();
    std::wstring modelsDir() const;
    std::wstring resolveModelPath() const;

    void onSnapshot(std::unique_ptr<win::FieldSnapshot> snap);
    void onApplyResult(std::unique_ptr<win::ApplyResult> r);
    void onSelection(std::unique_ptr<win::SelectionInfo> s);
    void onUnderlineRects(std::unique_ptr<win::UnderlineRects> r);
    void onWorker(std::unique_ptr<WorkerEvent> ev);
    void onHotkey(int id);
    void onDebounce();
    void onIdleTimer();
    void showTrayMenu();
    void startDownload(const std::string& modelId);

    void applyCurrent();
    void applyAll();
    void skipCurrent();
    void startRewrite(bool nextStyle);
    void sendEdits(std::vector<Edit> edits, const std::u16string& textBefore);

    RECT badgeAnchor() const;
    void refreshBadge();
    void refreshPopup();
    void updateUnderlines();
    void updateClickWatcher();
    void onClick(POINT pt);
    std::vector<size_t> popupSuggestions() const;
    void showPopup();
    void hidePopup();
    void updateActionHotkeys();
    bool sessionMatchesField() const;
    win::PopupModel buildPopupModel() const;

    HINSTANCE inst_ = nullptr;
    HWND hwnd_ = nullptr;
    Config cfg_;
    std::wstring cfgPath_;
    bool firstRun_ = false;

    std::unique_ptr<win::UiaService> uia_;
    std::unique_ptr<Worker> worker_;
    std::unique_ptr<win::Hotkeys> hotkeys_;
    std::unique_ptr<win::ClickWatcher> clicks_;
    win::Badge badge_;
    win::Popup popup_;
    win::Underlines underlines_;
    win::TrayIcon tray_;
    HICON appIcon_ = nullptr;

    // current field
    std::optional<win::FieldSnapshot> field_;
    // suggestions for the current field
    SuggestionSession session_;
    uint64_t sessionFieldId_ = 0;
    bool sessionValid_ = false;
    bool checking_ = false;
    std::string lastError_;
    int applyInFlight_ = 0;
    uint64_t nextToken_ = 1;

    // underline request last sent to the UIA thread
    struct UnderlineState {
        uint64_t generation = 0;
        uint64_t fieldId = 0;
        std::u16string text;
        std::vector<std::pair<size_t, size_t>> ranges;
        std::vector<size_t> suggestion;   // per range: index into session_.suggestions()
    } underline_;
    // where the underlines are on screen (for clicks), per rect: index into underline_.ranges
    std::vector<RECT> underlineRects_;
    std::vector<size_t> underlineRange_;
    // set while the popup shows a single suggestion opened by clicking its underline
    std::optional<size_t> focus_;

    // rewrite mode
    struct RewriteState {
        bool active = false;
        bool busy = false;
        uint64_t fieldId = 0;
        std::u16string fieldText;
        size_t start = 0, length = 0;
        std::u16string result;
        RewriteStyle style = RewriteStyle::Clear;
        std::string error;
    } rewrite_;

    bool modelLoading_ = false;
    bool modelErrorShown_ = false;
    bool downloading_ = false;
};

} // namespace gk
