#pragma once
#include <string>
#include <string_view>

namespace gk {

// All user-facing text in the core is UTF-16 (std::u16string): this matches the
// offsets used by UI Automation on Windows and NSString/QString elsewhere.
// The LLM works with UTF-8.
std::string    toUtf8(std::u16string_view s);
std::u16string toUtf16(std::string_view s);

bool isSpace(char16_t c);
bool isWordChar(char16_t c);     // letters (incl. Latin-1/Latin Extended-A), digits, apostrophes, hyphen-inside-word handled by tokenizer
char16_t toLowerSimple(char16_t c);
bool isUpperSimple(char16_t c);

std::u16string trim(std::u16string_view s);

} // namespace gk
