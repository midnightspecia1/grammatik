#pragma once
#include "core/Types.h"
#include <string_view>
#include <vector>

namespace gk {

struct Token {
    size_t start;
    size_t length;
    enum Type { Word, Space, Punct } type;
};

std::vector<Token> tokenize(std::u16string_view text);

// Word-level diff between `original` and `corrected`. Returns suggestions with
// offsets into `original`, sorted by start. Adjacent changes separated only by
// whitespace are merged into one suggestion.
std::vector<Suggestion> diffToSuggestions(std::u16string_view original, std::u16string_view corrected);

// Levenshtein distance (used to classify spelling vs grammar edits).
size_t editDistance(std::u16string_view a, std::u16string_view b, size_t cap = 64);

} // namespace gk
