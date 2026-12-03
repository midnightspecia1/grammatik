#pragma once
#include "core/Types.h"
#include <string_view>

namespace gk {
// Cheap heuristic: Polish diacritics + stop words vs English stop words.
Lang detectLanguage(std::u16string_view text);
}
