#include "core/CorrectionService.h"

#include "core/LangDetect.h"
#include "core/SentenceSplitter.h"
#include "core/TextDiff.h"
#include "core/Utf.h"

#include <chrono>

namespace gk {

namespace {
double msSince(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}

bool hasLetters(std::u16string_view s) {
    for (char16_t c : s) if (isWordChar(c) && !(c >= u'0' && c <= u'9')) return true;
    return false;
}

bool isTerminalPunct(char16_t c) { return c == u'.' || c == u'!' || c == u'?' || c == u'\x2026'; }

// Rejects outputs that are clearly not a correction of the input
// (model answered the question, translated, or hallucinated).
bool plausibleCorrection(std::u16string_view in, std::u16string_view out) {
    if (out.empty()) return false;
    const double ratio = double(out.size()) / double(std::max<size_t>(1, in.size()));
    if (in.size() > 20 && (ratio < 0.6 || ratio > 1.5)) return false;
    if (in.size() <= 20 && (out.size() > in.size() * 2 + 10)) return false;
    // Character-level distance: diacritic fixes ("poszlem" -> "poszedłem") are cheap,
    // a rewrite or translation is not.
    if (in.size() >= 20 && in.size() <= 1500) {
        size_t d = editDistance(in, out, 2000);
        if (d * 10 > in.size() * 4) return false;
    }
    return true;
}
} // namespace

CorrectionService::CorrectionService(LlmEngine& engine, size_t cacheCapacity)
    : engine_(engine), capacity_(cacheCapacity) {}

void CorrectionService::clearCache() {
    std::lock_guard<std::mutex> lk(cacheMu_);
    lru_.clear();
    index_.clear();
}

std::optional<std::u16string> CorrectionService::cacheGet(const std::u16string& key) {
    std::lock_guard<std::mutex> lk(cacheMu_);
    auto it = index_.find(key);
    if (it == index_.end()) return std::nullopt;
    lru_.splice(lru_.begin(), lru_, it->second);
    return it->second->second;
}

void CorrectionService::cachePut(const std::u16string& key, const std::u16string& value) {
    std::lock_guard<std::mutex> lk(cacheMu_);
    auto it = index_.find(key);
    if (it != index_.end()) {
        it->second->second = value;
        lru_.splice(lru_.begin(), lru_, it->second);
        return;
    }
    lru_.emplace_front(key, value);
    index_[key] = lru_.begin();
    while (lru_.size() > capacity_) {
        index_.erase(lru_.back().first);
        lru_.pop_back();
    }
}

std::optional<std::u16string> CorrectionService::correctChunk(std::u16string_view chunk, Lang lang,
                                                              const std::atomic<bool>* cancel, std::string* error,
                                                              bool* fromCache) {
    std::u16string key = std::u16string(1, char16_t('0' + int(lang))) + std::u16string(chunk);
    if (auto c = cacheGet(key)) {
        if (fromCache) *fromCache = true;
        return c;
    }
    if (fromCache) *fromCache = false;

    const std::string in = toUtf8(chunk);
    GenParams gp;
    gp.temperature = 0.0f;
    gp.maxTokens = std::max(32, engine_.countTokens(in) * 2 + 16);
    auto out = engine_.chat(buildCorrectionPrompt(in, lang), gp, cancel, nullptr, error);
    if (!out) return std::nullopt;

    std::u16string corrected = toUtf16(cleanModelOutput(*out, in));
    if (!plausibleCorrection(chunk, corrected)) corrected = std::u16string(chunk);
    cachePut(key, corrected);
    return corrected;
}

CheckResult CorrectionService::check(std::u16string_view text, const std::atomic<bool>* cancel) {
    CheckResult r;
    auto t0 = std::chrono::steady_clock::now();
    if (!engine_.isLoaded()) {
        r.error = "model not loaded";
        return r;
    }
    r.lang = detectLanguage(text);

    auto spans = splitSentences(text);
    for (size_t si = 0; si < spans.size(); ++si) {
        const Span& sp = spans[si];
        std::u16string_view chunk = text.substr(sp.start, sp.length);
        if (!hasLetters(chunk)) continue;
        ++r.chunksTotal;
        // Per-sentence language (texts mix EN and PL); fall back to the whole text.
        Lang lang = detectLanguage(chunk);
        if (lang == Lang::Unknown) lang = r.lang;

        bool cached = false;
        std::string err;
        auto corrected = correctChunk(chunk, lang, cancel, &err, &cached);
        if (!corrected) {
            r.error = err;
            r.ms = msSince(t0);
            return r;
        }
        if (cached) ++r.chunksFromCache;

        std::u16string fixed = *corrected;
        // The last sentence is probably still being typed: don't nag about the missing final period.
        const bool isLast = si + 1 == spans.size();
        if (isLast && !fixed.empty() && !chunk.empty() && isTerminalPunct(fixed.back()) && !isTerminalPunct(chunk.back()))
            fixed.pop_back();

        for (auto& s : diffToSuggestions(chunk, fixed)) {
            s.edit.start += sp.start;
            r.suggestions.push_back(std::move(s));
        }
    }
    r.ok = true;
    r.ms = msSince(t0);
    return r;
}

RewriteResult CorrectionService::rewrite(std::u16string_view text, RewriteStyle style, const std::atomic<bool>* cancel) {
    RewriteResult r;
    auto t0 = std::chrono::steady_clock::now();
    if (!engine_.isLoaded()) {
        r.error = "model not loaded";
        return r;
    }
    const std::string in = toUtf8(trim(text));
    if (in.empty()) {
        r.error = "empty text";
        return r;
    }
    GenParams gp;
    gp.temperature = 0.3f;
    gp.maxTokens = std::max(64, engine_.countTokens(in) * 3 + 32);
    std::string err;
    auto out = engine_.chat(buildRewritePrompt(in, detectLanguage(text), style), gp, cancel, nullptr, &err);
    r.ms = msSince(t0);
    if (!out) {
        r.error = err;
        return r;
    }
    r.text = toUtf16(cleanModelOutput(*out, in));
    r.ok = !r.text.empty();
    if (!r.ok) r.error = "empty model output";
    return r;
}

} // namespace gk
