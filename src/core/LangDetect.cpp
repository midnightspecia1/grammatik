#include "core/LangDetect.h"
#include "core/TextDiff.h"
#include "core/Utf.h"

#include <string>

namespace gk {

Lang detectLanguage(std::u16string_view text) {
    static const char16_t* plWords[] = {u"i", u"w", u"z", u"na", u"się", u"nie", u"to", u"jest", u"że", u"do", u"jak",
                                        u"co", u"ale", u"po", u"od", u"dla", u"tak", u"czy", u"jestem", u"mam", u"są",
                                        u"ten", u"ta", u"tym", u"już", u"mnie", u"ja", u"ty", u"bo", u"przez", u"jeśli",
                                        u"bardzo", u"może", u"tylko", u"też", u"jego", u"jej", u"być", u"było", u"dzień"};
    static const char16_t* enWords[] = {u"the", u"a", u"an", u"is", u"are", u"was", u"were", u"and", u"of", u"to", u"in",
                                        u"that", u"it", u"for", u"you", u"with", u"on", u"this", u"have", u"has", u"be",
                                        u"i", u"not", u"but", u"they", u"we", u"my", u"your", u"will", u"can", u"do",
                                        u"what", u"at", u"from", u"if", u"would", u"there", u"their", u"he", u"she"};
    int pl = 0, en = 0;
    for (char16_t c : text) {
        switch (c) {
            case 0x0105: case 0x0104: case 0x0107: case 0x0106: case 0x0119: case 0x0118:
            case 0x0142: case 0x0141: case 0x0144: case 0x0143: case 0x00F3: case 0x00D3:
            case 0x015B: case 0x015A: case 0x017A: case 0x0179: case 0x017C: case 0x017B:
                pl += 2;
                break;
            default: break;
        }
    }
    for (auto& tok : tokenize(text)) {
        if (tok.type != Token::Word) continue;
        std::u16string w;
        for (size_t i = 0; i < tok.length; ++i) w += toLowerSimple(text[tok.start + i]);
        for (auto p : plWords) if (w == p) { pl += 1; break; }
        for (auto e : enWords) if (w == e) { en += 1; break; }
        // English-only letter patterns
        if (w.find(u"th") != std::u16string::npos || w.find(u"wh") != std::u16string::npos) en += 1;
        if (w.find(u"sz") != std::u16string::npos || w.find(u"cz") != std::u16string::npos ||
            w.find(u"rz") != std::u16string::npos || w.find(u"ie") == w.size() - 2) pl += 1;
    }
    if (pl == 0 && en == 0) return Lang::Unknown;
    if (pl > en) return Lang::Polish;
    if (en > pl) return Lang::English;
    return Lang::Unknown;
}

} // namespace gk
