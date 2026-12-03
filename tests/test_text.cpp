#include "test.h"
#include "core/LangDetect.h"
#include "core/Prompts.h"
#include "core/SentenceSplitter.h"
#include "core/Utf.h"

using namespace gk;

TEST_CASE("utf: roundtrip") {
    std::string s = "Zażółć gęślą jaźń — 😀 ok";
    CHECK_EQ(toUtf8(toUtf16(s)), s);
    CHECK_EQ(toUtf16("ł").size(), size_t(1));
    CHECK_EQ(toUtf16("😀").size(), size_t(2));
}

TEST_CASE("utf: polish lowercase") {
    CHECK(toLowerSimple(u'Ł') == u'ł');
    CHECK(toLowerSimple(u'Ż') == u'ż');
    CHECK(toLowerSimple(u'Ą') == u'ą');
    CHECK(toLowerSimple(u'Ó') == u'ó');
    CHECK(isUpperSimple(u'Ś'));
    CHECK(!isUpperSimple(u'ś'));
}

TEST_CASE("split: sentences") {
    std::u16string t = u"Hello there. How are you? I'm fine, e.g. great! Mr. Smith came.\nNew line here";
    auto s = splitSentences(t);
    CHECK_EQ(s.size(), size_t(5));
    CHECK_EQ(std::u16string(t.substr(s[0].start, s[0].length)), std::u16string(u"Hello there."));
    CHECK_EQ(std::u16string(t.substr(s[2].start, s[2].length)), std::u16string(u"I'm fine, e.g. great!"));
    CHECK_EQ(std::u16string(t.substr(s[3].start, s[3].length)), std::u16string(u"Mr. Smith came."));
}

TEST_CASE("split: polish abbreviations") {
    std::u16string t = u"Kupiłem m.in. chleb, np. żytni. Potem wróciłem.";
    auto s = splitSentences(t);
    CHECK_EQ(s.size(), size_t(2));
}

TEST_CASE("lang: detect") {
    CHECK(detectLanguage(u"This is a simple English sentence with the words.") == Lang::English);
    CHECK(detectLanguage(u"To jest proste zdanie po polsku, które się sprawdza.") == Lang::Polish);
    CHECK(detectLanguage(u"Wczoraj poszlem do sklepu i kupilem chleb") == Lang::Polish);
}

TEST_CASE("clean: strips artifacts") {
    CHECK_EQ(cleanModelOutput("Corrected text: Hello world.", "helo world"), std::string("Hello world."));
    CHECK_EQ(cleanModelOutput("\"Hello world.\"", "helo world"), std::string("Hello world."));
    CHECK_EQ(cleanModelOutput("\"Hi\" he said.", "\"hi\" he sayd"), std::string("\"Hi\" he said."));
    CHECK_EQ(cleanModelOutput("Hello world.\n\nI fixed the spelling.", "helo world"), std::string("Hello world."));
}
