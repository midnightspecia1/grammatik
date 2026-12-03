#pragma once
#include "core/Types.h"

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace gk::win {

struct FieldSnapshot {
    uint64_t fieldId = 0;
    HWND hwnd = nullptr;
    DWORD pid = 0;
    std::wstring process;
    std::u16string text;
    bool tooLong = false;
    bool hasTextPattern = false;
    RECT fieldRect{};
    RECT caretRect{};
    bool hasCaret = false;
};

struct ApplyResult {
    uint64_t token = 0;
    uint64_t fieldId = 0;
    bool ok = false;
    std::string error;
};

struct SelectionInfo {
    uint64_t token = 0;
    uint64_t fieldId = 0;
    std::u16string text;     // full field text
    size_t start = 0;        // selection (or whole text when nothing is selected)
    size_t length = 0;
    bool ok = false;
};

// Owns a dedicated MTA thread that talks to UI Automation: polls the focused
// text field and executes edit commands. UIA calls are cross-process and can
// block, so they never run on the UI thread. Results are posted to `notify`:
//   msgBase+0: FieldSnapshot*  (nullptr = no editable field focused)
//   msgBase+1: ApplyResult*
//   msgBase+2: SelectionInfo*
// The receiver owns (and must delete) the pointers.
class UiaService {
public:
    UiaService(HWND notify, UINT msgBase);
    ~UiaService();

    void start();
    void stop();

    void setMaxTextLength(int n) { maxTextLength_ = n; }
    void setIgnoredApps(std::vector<std::wstring> apps);

    // Edits must be ordered from the end of the text to the start.
    void requestApply(uint64_t token, uint64_t fieldId, std::u16string expectedText, std::vector<Edit> edits);
    void requestSelection(uint64_t token, uint64_t fieldId);
    void requestRefresh();

private:
    struct Command {
        enum Kind { Apply, Selection } kind;
        uint64_t token = 0;
        uint64_t fieldId = 0;
        std::u16string expectedText;
        std::vector<Edit> edits;
    };
    void run();
    void poll();
    void execute(const Command& c);

    HWND notify_;
    UINT msgBase_;
    std::thread thread_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<Command> commands_;
    bool stop_ = false;
    bool forceRefresh_ = false;
    std::atomic<int> maxTextLength_{4000};
    std::vector<std::wstring> ignoredApps_;

    // last posted state (UIA thread only)
    FieldSnapshot last_;
    bool lastValid_ = false;

    struct Impl;
    Impl* impl_ = nullptr;   // UIA thread only
};

} // namespace gk::win
