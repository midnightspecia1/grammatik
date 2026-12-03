#pragma once
#include "core/Types.h"
#include <optional>
#include <vector>

namespace gk {

// Holds the suggestions for one text field snapshot and tracks how the text
// changes as the user applies or skips them. All offsets are kept relative to
// the *current* text (after the edits applied so far).
class SuggestionSession {
public:
    SuggestionSession() = default;
    SuggestionSession(std::u16string text, std::vector<Suggestion> suggestions);

    const std::u16string& text() const { return text_; }
    const std::vector<Suggestion>& suggestions() const { return items_; }
    size_t pendingCount() const;
    bool empty() const { return pendingCount() == 0; }

    // Index of the current pending suggestion (into suggestions()), if any.
    std::optional<size_t> currentIndex() const;
    const Suggestion* current() const;
    bool isPending(size_t i) const { return i < state_.size() && state_[i] == State::Pending; }

    // Applies the current suggestion to the internal text and returns the edit
    // that must be applied to the real field (offsets relative to the field
    // text *before* this edit).
    std::optional<Edit> acceptCurrent();

    // Applies all pending suggestions. Returned edits are ordered from the end
    // of the text to the start, so they can be applied sequentially without
    // offset adjustments.
    std::vector<Edit> acceptAll();

    // Marks the current suggestion as skipped and moves to the next one.
    bool skipCurrent();

    // Moves the cursor without changing anything.
    void selectNext();
    void selectPrev();
    void select(size_t i);

private:
    enum class State { Pending, Applied, Skipped };
    void applyToText(const Edit& e);
    void advance();

    std::u16string text_;
    std::vector<Suggestion> items_;
    std::vector<State> state_;
    size_t cursor_ = 0;
};

} // namespace gk
