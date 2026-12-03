#pragma once
#include <string_view>
#include <vector>

namespace gk {

struct Span { size_t start; size_t length; };

// Splits text into sentence-like chunks. Whitespace between sentences is not
// included in any chunk. Newlines always end a chunk.
std::vector<Span> splitSentences(std::u16string_view text);

} // namespace gk
