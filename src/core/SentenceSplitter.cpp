#include "core/SentenceSplitter.h"
#include "core/Utf.h"

namespace gk {

namespace {
bool isTerminal(char16_t c) { return c == u'.' || c == u'!' || c == u'?' || c == u'\x2026'; }
bool isCloser(char16_t c) { return c == u'"' || c == u'\'' || c == u')' || c == u'\x201D' || c == u'\x2019' || c == u'\x00BB'; }

// Common abbreviations (EN + PL) that do not end a sentence.
bool isAbbrevBefore(std::u16string_view text, size_t dotPos) {
    size_t b = dotPos;
    while (b > 0 && isWordChar(text[b - 1])) --b;
    std::u16string w;
    for (size_t i = b; i < dotPos; ++i) w += toLowerSimple(text[i]);
    if (w.size() == 1) return true; // initials: "J. Smith"
    static const char16_t* abbr[] = {u"mr", u"mrs", u"ms", u"dr", u"prof", u"etc", u"vs", u"e.g", u"i.e", u"inc", u"ltd",
                                     u"np", u"tzn", u"itd", u"itp", u"m.in", u"ul", u"godz", u"tj", u"wg", u"ok", u"pt",
                                     u"st", u"jr", u"sr", u"no", u"nr", u"tel", u"r", u"ds", u"mgr", u"inż", u"hab"};
    for (auto a : abbr) if (w == a) return true;
    return false;
}
} // namespace

std::vector<Span> splitSentences(std::u16string_view t) {
    std::vector<Span> out;
    size_t i = 0;
    auto push = [&](size_t s, size_t e) {
        while (s < e && isSpace(t[s])) ++s;
        while (e > s && isSpace(t[e - 1])) --e;
        if (e > s) out.push_back({s, e - s});
    };
    size_t start = 0;
    while (i < t.size()) {
        char16_t c = t[i];
        if (c == u'\n') {
            push(start, i);
            start = ++i;
            continue;
        }
        if (isTerminal(c)) {
            size_t j = i + 1;
            while (j < t.size() && (isTerminal(t[j]) || isCloser(t[j]))) ++j;
            bool endsHere = (j >= t.size()) || isSpace(t[j]);
            if (endsHere && c == u'.' && isAbbrevBefore(t, i)) endsHere = false;
            if (endsHere && j < t.size()) {
                // next non-space char must not be lowercase (avoids splitting "e.g. this")
                size_t k = j;
                while (k < t.size() && isSpace(t[k]) && t[k] != u'\n') ++k;
                if (k < t.size() && t[k] != u'\n' && isWordChar(t[k]) && !isUpperSimple(t[k]) &&
                    !(t[k] >= u'0' && t[k] <= u'9'))
                    endsHere = false;
            }
            if (endsHere) {
                push(start, j);
                start = i = j;
                continue;
            }
            i = j;
            continue;
        }
        ++i;
    }
    push(start, t.size());
    return out;
}

} // namespace gk
