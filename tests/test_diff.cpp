#include "test.h"
#include "core/TextDiff.h"
#include "core/Utf.h"

using namespace gk;

namespace {
std::u16string applyAllEdits(std::u16string text, std::vector<Suggestion> s) {
    for (size_t i = s.size(); i-- > 0;) text.replace(s[i].edit.start, s[i].edit.length, s[i].edit.replacement);
    return text;
}
} // namespace

TEST_CASE("diff: identical texts give no suggestions") {
    CHECK(diffToSuggestions(u"Hello world.", u"Hello world.").empty());
}

TEST_CASE("diff: single word spelling") {
    auto s = diffToSuggestions(u"I recieve mail.", u"I receive mail.");
    CHECK_EQ(s.size(), size_t(1));
    CHECK_EQ(s[0].original, std::u16string(u"recieve"));
    CHECK_EQ(s[0].edit.replacement, std::u16string(u"receive"));
    CHECK(s[0].kind == SuggestionKind::Spelling);
}

TEST_CASE("diff: insertion shows context word") {
    auto s = diffToSuggestions(u"I have apple.", u"I have an apple.");
    CHECK_EQ(s.size(), size_t(1));
    CHECK_EQ(s[0].original, std::u16string(u"apple"));
    CHECK_EQ(s[0].edit.replacement, std::u16string(u"an apple"));
}

TEST_CASE("diff: deletion of duplicated word") {
    auto s = diffToSuggestions(u"This is the the house.", u"This is the house.");
    CHECK_EQ(s.size(), size_t(1));
    CHECK_EQ(applyAllEdits(u"This is the the house.", s), std::u16string(u"This is the house."));
}

TEST_CASE("diff: punctuation insertion") {
    auto s = diffToSuggestions(u"Hi John how are you", u"Hi John, how are you");
    CHECK_EQ(s.size(), size_t(1));
    CHECK_EQ(s[0].original, std::u16string(u"John"));
    CHECK_EQ(s[0].edit.replacement, std::u16string(u"John,"));
    CHECK(s[0].kind == SuggestionKind::Punctuation);
}

TEST_CASE("diff: adjacent words merged") {
    auto s = diffToSuggestions(u"She have went home.", u"She has gone home.");
    CHECK_EQ(s.size(), size_t(1));
    CHECK_EQ(s[0].original, std::u16string(u"have went"));
    CHECK_EQ(s[0].edit.replacement, std::u16string(u"has gone"));
}

TEST_CASE("diff: polish diacritics") {
    std::u16string a = u"Wczoraj poszlem do sklepu i kupilem chleb";
    std::u16string b = u"Wczoraj poszedłem do sklepu i kupiłem chleb";
    auto s = diffToSuggestions(a, b);
    CHECK_EQ(s.size(), size_t(2));
    CHECK_EQ(applyAllEdits(a, s), b);
    CHECK(s[1].kind == SuggestionKind::Spelling);
}

TEST_CASE("diff: multiple separated edits apply correctly") {
    std::u16string a = u"i think their going to the libary tomorow, aint they?";
    std::u16string b = u"I think they're going to the library tomorrow, aren't they?";
    auto s = diffToSuggestions(a, b);
    CHECK(s.size() >= 4);
    CHECK_EQ(applyAllEdits(a, s), b);
}

TEST_CASE("diff: capitalization is spelling") {
    auto s = diffToSuggestions(u"hello there", u"Hello there");
    CHECK_EQ(s.size(), size_t(1));
    CHECK(s[0].kind == SuggestionKind::Spelling);
}

TEST_CASE("diff: roundtrip on random-ish rewrites") {
    const char16_t* pairs[][2] = {
        {u"a b c d e", u"a x c y e"},
        {u"one two three", u"zero one two three four"},
        {u"Hello,world!", u"Hello, world!"},
        {u"  leading and trailing  ", u"  leading, and trailing.  "},
        {u"x", u""},
        {u"", u"new text"},
    };
    for (auto& p : pairs) {
        auto s = diffToSuggestions(p[0], p[1]);
        CHECK_EQ(applyAllEdits(p[0], s), std::u16string(p[1]));
    }
}

TEST_CASE("editDistance basic") {
    CHECK_EQ(editDistance(u"kitten", u"sitting"), size_t(3));
    CHECK_EQ(editDistance(u"abc", u"abc"), size_t(0));
}
