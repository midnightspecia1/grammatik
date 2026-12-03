#pragma once
#include "core/LlmEngine.h"
#include "core/Types.h"

#include <string>
#include <vector>

namespace gk {

enum class RewriteStyle { Formal, Casual, Friendly, Concise, Business, Clear };

const char* styleId(RewriteStyle s);          // "formal", ...
const char* styleDisplayName(RewriteStyle s); // "Formal", ...
bool parseStyle(const std::string& id, RewriteStyle& out);
const std::vector<RewriteStyle>& allStyles();

std::vector<ChatMessage> buildCorrectionPrompt(const std::string& textUtf8, Lang lang);
std::vector<ChatMessage> buildRewritePrompt(const std::string& textUtf8, Lang lang, RewriteStyle style);

// Cleans up typical small-model artifacts: "Corrected text:" prefixes,
// wrapping quotes, code fences, trailing explanations.
std::string cleanModelOutput(const std::string& output, const std::string& input);

} // namespace gk
