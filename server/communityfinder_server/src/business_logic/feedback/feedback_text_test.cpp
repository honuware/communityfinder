#include "business_logic/feedback/feedback_text.h"

#include <gtest/gtest.h>

// CM1 §3.1 — the text checks the public forms share.
namespace Feedback {
namespace {

TEST(FeedbackTextTest, ASitePathIsOursAndPlain) {
    EXPECT_TRUE(IsSitePath("/events/12"));
    EXPECT_TRUE(IsSitePath("/events/series/t4t%20night"));
    EXPECT_TRUE(IsSitePath("/guide/orgs/rain-city_league.v2~x"));
    EXPECT_FALSE(IsSitePath("/"));
    EXPECT_FALSE(IsSitePath(""));
    EXPECT_FALSE(IsSitePath("events/12"));
    EXPECT_FALSE(IsSitePath("//elsewhere.example/x"));
    EXPECT_FALSE(IsSitePath("https://elsewhere.example/x"));
    EXPECT_FALSE(IsSitePath("/events/1\"><b>"));
    EXPECT_FALSE(IsSitePath("/events/1?x=2"));
    EXPECT_FALSE(IsSitePath("/events/1 2"));
}

TEST(FeedbackTextTest, AnEmailLooksLikeOne) {
    EXPECT_TRUE(LooksLikeEmail("visitor@example.com"));
    EXPECT_TRUE(LooksLikeEmail("a.b+c@mail.example.org"));
    EXPECT_FALSE(LooksLikeEmail("visitor at example"));
    EXPECT_FALSE(LooksLikeEmail("@example.com"));
    EXPECT_FALSE(LooksLikeEmail("a@b@example.com"));
    EXPECT_FALSE(LooksLikeEmail("a@example"));
    EXPECT_FALSE(LooksLikeEmail("a@.example.com"));
    EXPECT_FALSE(LooksLikeEmail("a@example.com."));
    EXPECT_FALSE(LooksLikeEmail("a@example..com"));
    EXPECT_FALSE(LooksLikeEmail("a b@example.com"));
    EXPECT_FALSE(LooksLikeEmail("a@example.com\r\nBcc: x@example.com"));
}

TEST(FeedbackTextTest, EscapingKeepsTypedTextFromBeingMarkupOrAPlaceholder) {
    EXPECT_EQ(EscapeHtml("<b>&\"'{name}"), "&lt;b&gt;&amp;&quot;&#39;&#123;name&#125;");
    EXPECT_EQ(EscapeLines("one\r\ntwo\n<three>"), "one<br>\ntwo<br>\n&lt;three&gt;");
    EXPECT_EQ(OneLine("Line one\r\nBcc: x@example.com\t!"), "Line one  Bcc: x@example.com !");
    EXPECT_EQ(Lower("Site@Example.ORG"), "site@example.org");
}

TEST(FeedbackTextTest, CharactersAreCountedAsAPersonSeesThem) {
    EXPECT_EQ(CharacterCount(""), 0u);
    EXPECT_EQ(CharacterCount("abc"), 3u);
    // "cafe" with an accented e is five bytes, four characters; the rainbow
    // flag emoji is fourteen bytes, four code points.
    EXPECT_EQ(CharacterCount("caf\xC3\xA9"), 4u);
    EXPECT_EQ(CharacterCount("\xF0\x9F\x8F\xB3\xEF\xB8\x8F\xE2\x80\x8D\xF0\x9F\x8C\x88"), 4u);
}

}  // namespace
}  // namespace Feedback
