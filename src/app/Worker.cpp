#include "app/Worker.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace gk {

Worker::Worker(Callback cb) : cb_(std::move(cb)), service_(engine_) {
    thread_ = std::thread([this] { run(); });
}

Worker::~Worker() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        stop_ = true;
        queue_.clear();
    }
    cancelCurrent_ = true;
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

std::chrono::steady_clock::time_point Worker::lastUse() const {
    std::lock_guard<std::mutex> lk(mu_);
    return lastUse_;
}

void Worker::setModel(const EngineParams& p) {
    std::lock_guard<std::mutex> lk(mu_);
    if (p.modelPath == wanted_.modelPath && p.nGpuLayers == wanted_.nGpuLayers && p.nCtx == wanted_.nCtx &&
        p.nThreads == wanted_.nThreads)
        return;
    wanted_ = p;
    wantedChanged_ = true;
    service_.clearCache();
}

void Worker::unload() {
    enqueue(Job{Job::Unload});
}

void Worker::enqueue(Job j) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (j.kind != Job::Unload) {
            // drop queued jobs of the same kind; cancel the running one
            for (auto it = queue_.begin(); it != queue_.end();) {
                if (it->kind == j.kind) it = queue_.erase(it); else ++it;
            }
            if (hasCurrent_ && currentKind_ == j.kind) cancelCurrent_ = true;
            // a rewrite request is user-initiated: it cancels background checks too
            if (j.kind == Job::Rewrite && hasCurrent_ && currentKind_ == Job::Check) cancelCurrent_ = true;
        }
        queue_.push_back(std::move(j));
    }
    cv_.notify_one();
}

uint64_t Worker::requestCheck(uint64_t fieldId, std::u16string text) {
    Job j{Job::Check};
    j.id = nextId_++;
    j.fieldId = fieldId;
    j.text = std::move(text);
    uint64_t id = j.id;
    enqueue(std::move(j));
    return id;
}

uint64_t Worker::requestRewrite(uint64_t fieldId, std::u16string text, size_t rangeStart, size_t rangeLength,
                                RewriteStyle style) {
    Job j{Job::Rewrite};
    j.id = nextId_++;
    j.fieldId = fieldId;
    j.text = std::move(text);
    j.rangeStart = rangeStart;
    j.rangeLength = rangeLength;
    j.style = style;
    uint64_t id = j.id;
    enqueue(std::move(j));
    return id;
}

void Worker::cancelAll() {
    std::lock_guard<std::mutex> lk(mu_);
    queue_.erase(std::remove_if(queue_.begin(), queue_.end(), [](const Job& j) { return j.kind != Job::Unload; }),
                 queue_.end());
    if (hasCurrent_) cancelCurrent_ = true;
}

bool Worker::ensureLoaded() {
    EngineParams p;
    bool changed;
    {
        std::lock_guard<std::mutex> lk(mu_);
        p = wanted_;
        changed = wantedChanged_;
        wantedChanged_ = false;
    }
    if (engine_.isLoaded() && !changed) return true;
    if (p.modelPath.empty()) {
        auto ev = std::make_unique<WorkerEvent>();
        ev->type = WorkerEvent::ModelLoadFailed;
        ev->message = "No model configured";
        cb_(std::move(ev));
        return false;
    }
    {
        auto ev = std::make_unique<WorkerEvent>();
        ev->type = WorkerEvent::ModelLoading;
        ev->message = p.modelPath;
        cb_(std::move(ev));
    }
    std::string err;
    if (!engine_.load(p, &err)) {
        auto ev = std::make_unique<WorkerEvent>();
        ev->type = WorkerEvent::ModelLoadFailed;
        ev->message = err;
        cb_(std::move(ev));
        return false;
    }
    auto ev = std::make_unique<WorkerEvent>();
    ev->type = WorkerEvent::ModelLoaded;
    ev->message = engine_.modelName();
    cb_(std::move(ev));
    return true;
}

void Worker::run() {
#ifdef _WIN32
    // Keep the machine responsive: inference runs below normal priority.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lk(mu_);
            cv_.wait(lk, [&] { return stop_ || !queue_.empty(); });
            if (stop_) return;
            job = std::move(queue_.front());
            queue_.pop_front();
            hasCurrent_ = true;
            currentKind_ = job.kind;
            cancelCurrent_ = false;
        }
        busy_ = true;
        if (job.kind == Job::Unload) {
            if (engine_.isLoaded()) {
                engine_.unload();
                std::lock_guard<std::mutex> lk(mu_);
                wantedChanged_ = true;  // force reload next time
                auto ev = std::make_unique<WorkerEvent>();
                ev->type = WorkerEvent::ModelUnloaded;
                cb_(std::move(ev));
            }
        } else if (ensureLoaded()) {
            auto ev = std::make_unique<WorkerEvent>();
            ev->fieldId = job.fieldId;
            ev->requestId = job.id;
            ev->text = job.text;
            if (job.kind == Job::Check) {
                ev->type = WorkerEvent::CheckDone;
                ev->check = service_.check(job.text, &cancelCurrent_);
            } else {
                ev->type = WorkerEvent::RewriteDone;
                ev->rangeStart = job.rangeStart;
                ev->rangeLength = job.rangeLength;
                ev->style = job.style;
                ev->rewrite = service_.rewrite(std::u16string_view(job.text).substr(job.rangeStart, job.rangeLength),
                                               job.style, &cancelCurrent_);
            }
            if (!cancelCurrent_) cb_(std::move(ev));
        }
        {
            std::lock_guard<std::mutex> lk(mu_);
            hasCurrent_ = false;
            lastUse_ = std::chrono::steady_clock::now();
        }
        busy_ = false;
    }
}

} // namespace gk
