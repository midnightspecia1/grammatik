#pragma once
#include "core/LlmEngine.h"
#include "core/Prompts.h"
#include "core/Types.h"

#include <atomic>
#include <list>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace gk {

struct CheckResult {
    bool ok = false;
    std::string error;
    Lang lang = Lang::Unknown;
    std::vector<Suggestion> suggestions;  // offsets into the checked text
    int chunksTotal = 0;
    int chunksFromCache = 0;
    double ms = 0;
};

struct RewriteResult {
    bool ok = false;
    std::string error;
    std::u16string text;
    double ms = 0;
};

// Grammar check & rewrite on top of LlmEngine. Text is split into sentences;
// each sentence is corrected separately and cached, so while the user types
// only the sentence being edited goes to the model.
class CorrectionService {
public:
    explicit CorrectionService(LlmEngine& engine, size_t cacheCapacity = 2000);

    CheckResult check(std::u16string_view text, const std::atomic<bool>* cancel = nullptr);
    RewriteResult rewrite(std::u16string_view text, RewriteStyle style, const std::atomic<bool>* cancel = nullptr);

    // Single sentence/paragraph correction (no splitting). Used by the CLI corpus runner.
    std::optional<std::u16string> correctChunk(std::u16string_view chunk, Lang lang, const std::atomic<bool>* cancel,
                                               std::string* error = nullptr, bool* fromCache = nullptr);

    void clearCache();

private:
    std::optional<std::u16string> cacheGet(const std::u16string& key);
    void cachePut(const std::u16string& key, const std::u16string& value);

    LlmEngine& engine_;
    size_t capacity_;
    std::mutex cacheMu_;
    std::list<std::pair<std::u16string, std::u16string>> lru_;
    std::unordered_map<std::u16string, decltype(lru_)::iterator> index_;
};

} // namespace gk
