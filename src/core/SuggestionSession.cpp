#include "core/SuggestionSession.h"

#include <algorithm>

namespace gk {

SuggestionSession::SuggestionSession(std::u16string text, std::vector<Suggestion> suggestions)
    : text_(std::move(text)), items_(std::move(suggestions)) {
    std::sort(items_.begin(), items_.end(),
              [](const Suggestion& a, const Suggestion& b) { return a.edit.start < b.edit.start; });
    // drop overlapping suggestions (keep the first)
    std::vector<Suggestion> clean;
    size_t end = 0;
    for (auto& s : items_) {
        if (!clean.empty() && s.edit.start < end) continue;
        if (s.edit.start + s.edit.length > text_.size()) continue;
        end = s.edit.start + s.edit.length;
        clean.push_back(std::move(s));
    }
    items_ = std::move(clean);
    state_.assign(items_.size(), State::Pending);
    cursor_ = 0;
}

size_t SuggestionSession::pendingCount() const {
    return (size_t)std::count(state_.begin(), state_.end(), State::Pending);
}

std::optional<size_t> SuggestionSession::currentIndex() const {
    if (cursor_ < items_.size() && state_[cursor_] == State::Pending) return cursor_;
    return std::nullopt;
}

const Suggestion* SuggestionSession::current() const {
    auto i = currentIndex();
    return i ? &items_[*i] : nullptr;
}

void SuggestionSession::advance() {
    if (items_.empty()) return;
    for (size_t k = 1; k <= items_.size(); ++k) {
        size_t i = (cursor_ + k) % items_.size();
        if (state_[i] == State::Pending) { cursor_ = i; return; }
    }
    // nothing pending; keep cursor where it is (currentIndex() returns nullopt)
}

void SuggestionSession::applyToText(const Edit& e) {
    text_.replace(e.start, e.length, e.replacement);
}

std::optional<Edit> SuggestionSession::acceptCurrent() {
    auto idx = currentIndex();
    if (!idx) return std::nullopt;
    Suggestion& s = items_[*idx];
    Edit e = s.edit;
    applyToText(e);
    state_[*idx] = State::Applied;
    const long long delta = (long long)e.replacement.size() - (long long)e.length;
    for (size_t i = *idx + 1; i < items_.size(); ++i) items_[i].edit.start = size_t((long long)items_[i].edit.start + delta);
    // keep the applied suggestion describing its new span
    s.edit.length = e.replacement.size();
    advance();
    return e;
}

std::vector<Edit> SuggestionSession::acceptAll() {
    std::vector<Edit> edits;
    for (size_t i = items_.size(); i-- > 0;) {
        if (state_[i] != State::Pending) continue;
        Edit e = items_[i].edit;
        applyToText(e);
        state_[i] = State::Applied;
        edits.push_back(std::move(e));
    }
    return edits;
}

bool SuggestionSession::skipCurrent() {
    auto idx = currentIndex();
    if (!idx) return false;
    state_[*idx] = State::Skipped;
    advance();
    return true;
}

void SuggestionSession::selectNext() { if (pendingCount()) advance(); }

void SuggestionSession::selectPrev() {
    if (!pendingCount()) return;
    for (size_t k = 1; k <= items_.size(); ++k) {
        size_t i = (cursor_ + items_.size() - k) % items_.size();
        if (state_[i] == State::Pending) { cursor_ = i; return; }
    }
}

void SuggestionSession::select(size_t i) {
    if (i < items_.size() && state_[i] == State::Pending) cursor_ = i;
}

} // namespace gk
