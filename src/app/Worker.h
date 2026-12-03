#pragma once
#include "core/CorrectionService.h"
#include "core/LlmEngine.h"
#include "core/Prompts.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace gk {

// Results delivered from the worker thread. The callback is invoked on the
// worker thread; the app marshals it to the UI thread.
struct WorkerEvent {
    enum Type { ModelLoading, ModelLoaded, ModelLoadFailed, ModelUnloaded, CheckDone, RewriteDone } type;
    uint64_t fieldId = 0;
    uint64_t requestId = 0;
    std::u16string text;           // the text that was checked / rewritten
    size_t rangeStart = 0;         // rewrite: range of the field text that was rewritten
    size_t rangeLength = 0;
    RewriteStyle style = RewriteStyle::Clear;
    CheckResult check;
    RewriteResult rewrite;
    std::string message;
};

class Worker {
public:
    using Callback = std::function<void(std::unique_ptr<WorkerEvent>)>;

    Worker(Callback cb);
    ~Worker();

    void setModel(const EngineParams& p);   // takes effect on next request (reloads if changed)
    void unload();

    // Newer requests replace and cancel older pending/running ones of the same kind.
    uint64_t requestCheck(uint64_t fieldId, std::u16string text);
    uint64_t requestRewrite(uint64_t fieldId, std::u16string text, size_t rangeStart, size_t rangeLength, RewriteStyle style);
    void cancelAll();

    bool isBusy() const { return busy_; }
    bool isLoaded() const { return engine_.isLoaded(); }
    std::chrono::steady_clock::time_point lastUse() const;
    std::string modelName() const { return engine_.modelName(); }

private:
    struct Job {
        enum Kind { Check, Rewrite, Unload } kind;
        uint64_t id = 0;
        uint64_t fieldId = 0;
        std::u16string text;
        size_t rangeStart = 0, rangeLength = 0;
        RewriteStyle style = RewriteStyle::Clear;
    };
    void run();
    bool ensureLoaded();
    void enqueue(Job j);

    Callback cb_;
    LlmEngine engine_;
    CorrectionService service_;
    std::thread thread_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::deque<Job> queue_;
    bool stop_ = false;
    std::atomic<bool> cancelCurrent_{false};
    Job::Kind currentKind_ = Job::Check;
    bool hasCurrent_ = false;
    std::atomic<bool> busy_{false};
    std::atomic<uint64_t> nextId_{1};
    EngineParams wanted_;
    bool wantedChanged_ = false;
    std::chrono::steady_clock::time_point lastUse_ = std::chrono::steady_clock::now();
};

} // namespace gk
