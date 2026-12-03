#include "core/TextDiff.h"
#include "core/Utf.h"

#include <algorithm>

namespace gk {

const char* kindName(SuggestionKind k) {
    switch (k) {
        case SuggestionKind::Spelling:    return "Spelling";
        case SuggestionKind::Grammar:     return "Grammar";
        case SuggestionKind::Punctuation: return "Punctuation";
        case SuggestionKind::Style:       return "Style";
        case SuggestionKind::Rewrite:     return "Rewrite";
    }
    return "?";
}

const char* langName(Lang l) {
    switch (l) {
        case Lang::English: return "English";
        case Lang::Polish:  return "Polish";
        default:            return "Unknown";
    }
}

std::vector<Token> tokenize(std::u16string_view t) {
    std::vector<Token> out;
    size_t i = 0;
    while (i < t.size()) {
        size_t s = i;
        if (isSpace(t[i])) {
            while (i < t.size() && isSpace(t[i])) ++i;
            out.push_back({s, i - s, Token::Space});
        } else if (isWordChar(t[i])) {
            while (i < t.size()) {
                if (isWordChar(t[i])) { ++i; continue; }
                // keep hyphenated words together: "well-known", "e-mail"
                if (t[i] == u'-' && i + 1 < t.size() && isWordChar(t[i + 1]) && i > s) { ++i; continue; }
                break;
            }
            out.push_back({s, i - s, Token::Word});
        } else {
            // surrogate pairs stay together
            if (t[i] >= 0xD800 && t[i] <= 0xDBFF && i + 1 < t.size()) i += 2; else ++i;
            out.push_back({s, i - s, Token::Punct});
        }
    }
    return out;
}

size_t editDistance(std::u16string_view a, std::u16string_view b, size_t cap) {
    if (a.size() > cap || b.size() > cap) return cap;
    std::vector<size_t> prev(b.size() + 1), cur(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j) prev[j] = j;
    for (size_t i = 1; i <= a.size(); ++i) {
        cur[0] = i;
        for (size_t j = 1; j <= b.size(); ++j) {
            size_t sub = prev[j - 1] + (toLowerSimple(a[i - 1]) == toLowerSimple(b[j - 1]) ? 0 : 1);
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, sub});
        }
        std::swap(prev, cur);
    }
    return prev[b.size()];
}

namespace {

enum class Op { Equal, Del, Ins };

// LCS-based diff over token strings. Texts handled here are sentences/paragraphs,
// so the O(n*m) table is small. Falls back to "replace all" when too large.
std::vector<std::pair<Op, size_t>> lcsDiff(const std::vector<std::u16string_view>& a,
                                           const std::vector<std::u16string_view>& b, bool& tooLarge) {
    const size_t n = a.size(), m = b.size();
    tooLarge = (n + 1) * (m + 1) > 4'000'000;
    std::vector<std::pair<Op, size_t>> ops;
    if (tooLarge) return ops;

    // trim common prefix/suffix for speed
    size_t pre = 0;
    while (pre < n && pre < m && a[pre] == b[pre]) ++pre;
    size_t suf = 0;
    while (suf < n - pre && suf < m - pre && a[n - 1 - suf] == b[m - 1 - suf]) ++suf;

    const size_t N = n - pre - suf, M = m - pre - suf;
    std::vector<uint32_t> dp((N + 1) * (M + 1), 0);
    auto at = [&](size_t i, size_t j) -> uint32_t& { return dp[i * (M + 1) + j]; };
    for (size_t i = N; i-- > 0;)
        for (size_t j = M; j-- > 0;)
            at(i, j) = (a[pre + i] == b[pre + j]) ? at(i + 1, j + 1) + 1 : std::max(at(i + 1, j), at(i, j + 1));

    for (size_t k = 0; k < pre; ++k) ops.push_back({Op::Equal, k});
    size_t i = 0, j = 0;
    while (i < N && j < M) {
        if (a[pre + i] == b[pre + j]) { ops.push_back({Op::Equal, pre + i}); ++i; ++j; }
        else if (at(i + 1, j) >= at(i, j + 1)) { ops.push_back({Op::Del, pre + i}); ++i; }
        else { ops.push_back({Op::Ins, pre + j}); ++j; }
    }
    while (i < N) { ops.push_back({Op::Del, pre + i}); ++i; }
    while (j < M) { ops.push_back({Op::Ins, pre + j}); ++j; }
    for (size_t k = 0; k < suf; ++k) ops.push_back({Op::Equal, n - suf + k});
    return ops;
}

SuggestionKind classify(std::u16string_view orig, std::u16string_view repl) {
    auto onlyPunctOrSpace = [](std::u16string_view s) {
        for (char16_t c : s) if (isWordChar(c)) return false;
        return true;
    };
    auto stripPunct = [](std::u16string_view s) {
        std::u16string r;
        for (char16_t c : s) if (isWordChar(c)) r += toLowerSimple(c);
        return r;
    };
    if (onlyPunctOrSpace(orig) && onlyPunctOrSpace(repl)) return SuggestionKind::Punctuation;
    if (stripPunct(orig) == stripPunct(repl)) {
        // same letters, different punctuation/case
        bool caseOnly = orig.size() == repl.size();
        if (caseOnly) {
            for (size_t i = 0; i < orig.size(); ++i)
                if (toLowerSimple(orig[i]) != toLowerSimple(repl[i])) { caseOnly = false; break; }
        }
        return caseOnly ? SuggestionKind::Spelling : SuggestionKind::Punctuation;
    }
    // single word -> single word with small edit distance: spelling
    auto words = [](std::u16string_view s) {
        int w = 0;
        for (auto& t : tokenize(s)) if (t.type == Token::Word) ++w;
        return w;
    };
    if (words(orig) == 1 && words(repl) == 1) {
        size_t d = editDistance(orig, repl);
        size_t len = std::max(orig.size(), repl.size());
        if (d <= 2 || d * 3 <= len) return SuggestionKind::Spelling;
    }
    return SuggestionKind::Grammar;
}

} // namespace

std::vector<Suggestion> diffToSuggestions(std::u16string_view original, std::u16string_view corrected) {
    std::vector<Suggestion> out;
    if (original == corrected) return out;

    auto ta = tokenize(original);
    auto tb = tokenize(corrected);
    std::vector<std::u16string_view> sa, sb;
    sa.reserve(ta.size());
    sb.reserve(tb.size());
    for (auto& t : ta) sa.push_back(original.substr(t.start, t.length));
    for (auto& t : tb) sb.push_back(corrected.substr(t.start, t.length));

    bool tooLarge = false;
    auto ops = lcsDiff(sa, sb, tooLarge);
    if (tooLarge) {
        Suggestion s;
        s.edit = {0, original.size(), std::u16string(corrected)};
        s.original = std::u16string(original);
        s.kind = SuggestionKind::Grammar;
        out.push_back(std::move(s));
        return out;
    }

    // Walk ops, building "hunks" of changes. Track positions in original (token index).
    struct Hunk { size_t aBegin, aEnd; size_t bBegin, bEnd; };  // token index ranges [begin,end)
    std::vector<Hunk> hunks;
    size_t ai = 0, bi = 0;
    size_t k = 0;
    while (k < ops.size()) {
        if (ops[k].first == Op::Equal) { ++ai; ++bi; ++k; continue; }
        Hunk h{ai, ai, bi, bi};
        while (k < ops.size() && ops[k].first != Op::Equal) {
            if (ops[k].first == Op::Del) { ++ai; h.aEnd = ai; }
            else { ++bi; h.bEnd = bi; }
            ++k;
        }
        h.aEnd = ai; h.bEnd = bi;
        hunks.push_back(h);
    }

    // Merge hunks separated only by whitespace tokens (in both texts).
    std::vector<Hunk> merged;
    for (auto& h : hunks) {
        if (!merged.empty()) {
            Hunk& p = merged.back();
            bool gapIsSpace = true;
            if (h.aBegin - p.aEnd > 1 || h.bBegin - p.bEnd > 1) gapIsSpace = false;
            for (size_t t = p.aEnd; t < h.aBegin && gapIsSpace; ++t) if (ta[t].type != Token::Space) gapIsSpace = false;
            if (gapIsSpace) { p.aEnd = h.aEnd; p.bEnd = h.bEnd; continue; }
        }
        merged.push_back(h);
    }

    auto spanA = [&](size_t b, size_t e) -> std::pair<size_t, size_t> {
        if (b == e) {
            size_t pos = b < ta.size() ? ta[b].start : original.size();
            return {pos, pos};
        }
        return {ta[b].start, ta[e - 1].start + ta[e - 1].length};
    };
    auto spanB = [&](size_t b, size_t e) -> std::pair<size_t, size_t> {
        if (b == e) {
            size_t pos = b < tb.size() ? tb[b].start : corrected.size();
            return {pos, pos};
        }
        return {tb[b].start, tb[e - 1].start + tb[e - 1].length};
    };

    for (auto& h : merged) {
        size_t aB = h.aBegin, aE = h.aEnd, bB = h.bBegin, bE = h.bEnd;
        // Pure insertions/deletions are hard to show; widen to include the
        // neighbouring word so the user sees context ("a apple" -> "an apple").
        bool onlySpaceChange = true;
        for (size_t t = aB; t < aE; ++t) if (ta[t].type != Token::Space) onlySpaceChange = false;
        for (size_t t = bB; t < bE; ++t) if (tb[t].type != Token::Space) onlySpaceChange = false;
        if ((aB == aE || bB == bE) && !onlySpaceChange) {
            if (aE < ta.size() && bE < tb.size() && ta[aE].type == Token::Word && sa[aE] == sb[bE]) {
                ++aE; ++bE;                                   // "apple" -> "an apple"
            } else if (aB > 0 && bB > 0 && ta[aB - 1].type == Token::Word && sa[aB - 1] == sb[bB - 1]) {
                --aB; --bB;                                   // "word" -> "word,"
            } else if (aE < ta.size() && bE < tb.size() && sa[aE] == sb[bE]) {
                ++aE; ++bE;
            } else if (aB > 0 && bB > 0 && sa[aB - 1] == sb[bB - 1]) {
                --aB; --bB;
            }
        }
        auto [as, ae] = spanA(aB, aE);
        auto [bs, be] = spanB(bB, bE);
        Suggestion s;
        s.edit.start = as;
        s.edit.length = ae - as;
        s.edit.replacement = std::u16string(corrected.substr(bs, be - bs));
        s.original = std::u16string(original.substr(as, ae - as));
        if (s.original == s.edit.replacement) continue;
        s.kind = classify(s.original, s.edit.replacement);
        out.push_back(std::move(s));
    }
    return out;
}

} // namespace gk
