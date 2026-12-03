#pragma once
#include <cstdint>
#include <string>

namespace gk {

enum class Lang { Unknown, English, Polish };

enum class SuggestionKind { Spelling, Grammar, Punctuation, Style, Rewrite };

// A single replacement in a UTF-16 text: text[start, start+length) -> replacement.
struct Edit {
    size_t start = 0;
    size_t length = 0;
    std::u16string replacement;
};

struct Suggestion {
    Edit edit;
    std::u16string original;     // text[start, start+length) at the time of the check
    SuggestionKind kind = SuggestionKind::Grammar;
};

const char* kindName(SuggestionKind k);
const char* langName(Lang l);

} // namespace gk
