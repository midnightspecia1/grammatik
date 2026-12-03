#include "test.h"
#include "core/SuggestionSession.h"
#include "core/TextDiff.h"

using namespace gk;

namespace {
std::u16string applyEdits(std::u16string text, const std::vector<Edit>& edits) {
    for (auto& e : edits) text.replace(e.start, e.length, e.replacement);
    return text;
}
const std::u16string kOrig = u"i think their going to the libary tomorow.";
const std::u16string kFixed = u"I think they're going to the library tomorrow.";
} // namespace

TEST_CASE("session: accept all") {
    SuggestionSession s(kOrig, diffToSuggestions(kOrig, kFixed));
    CHECK(s.pendingCount() >= 3);
    auto edits = s.acceptAll();
    CHECK_EQ(applyEdits(kOrig, edits), kFixed);
    CHECK_EQ(s.text(), kFixed);
    CHECK_EQ(s.pendingCount(), size_t(0));
}

TEST_CASE("session: accept one by one equals accept all") {
    SuggestionSession s(kOrig, diffToSuggestions(kOrig, kFixed));
    std::u16string field = kOrig;
    while (auto e = s.acceptCurrent()) field.replace(e->start, e->length, e->replacement);
    CHECK_EQ(field, kFixed);
    CHECK_EQ(s.text(), kFixed);
}

TEST_CASE("session: skip then accept rest") {
    SuggestionSession s(kOrig, diffToSuggestions(kOrig, kFixed));
    std::u16string field = kOrig;
    CHECK(s.skipCurrent());  // skip "i" -> "I"
    if (auto e = s.acceptCurrent()) field.replace(e->start, e->length, e->replacement);
    for (auto& e : s.acceptAll()) field.replace(e.start, e.length, e.replacement);
    CHECK_EQ(field, s.text());
    CHECK(field[0] == u'i');
    CHECK(field.find(u"library tomorrow") != std::u16string::npos);
}

TEST_CASE("session: overlapping suggestions dropped") {
    std::vector<Suggestion> v(2);
    v[0].edit = {0, 5, u"X"};
    v[1].edit = {3, 4, u"Y"};
    SuggestionSession s(u"0123456789", v);
    CHECK_EQ(s.suggestions().size(), size_t(1));
}

TEST_CASE("session: navigation wraps") {
    SuggestionSession s(kOrig, diffToSuggestions(kOrig, kFixed));
    auto first = s.currentIndex();
    CHECK(first.has_value());
    for (size_t i = 0; i < s.suggestions().size(); ++i) s.selectNext();
    CHECK(s.currentIndex() == first);
    s.selectPrev();
    CHECK(s.currentIndex() != first);
}
