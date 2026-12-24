#include "business_logic/registry/content_blocks.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace Registry {
namespace {

using Facts = std::vector<std::string>;

TEST(ContentTextBlocksTest, ABodyIsItsParagraphsHeadingsItemsAndRows) {
    const std::vector<TextBlock> blocks = BlocksOf(
        "One line\nand its second.\n"   // 1
        "\n"
        "## A heading ##\n"             // 4
        "Prices, January 2027:\n"       // 5
        "- Cover is $5\n"               // 6
        "  on Fridays\n"
        "  - after 9 PM\n"              // 8
        "- Free\n"                      // 9
        "\n"
        "> A quote.\n"                  // 11
        "\n"
        "| Night | Cover, 1/2027 |\n"   // 13
        "|---|---|\n"
        "| Friday | $5 |\n");           // 15
    ASSERT_EQ(blocks.size(), 9u);
    const auto is = [&](std::size_t at, BlockKind kind, int line, const std::string& text,
                        const std::vector<std::size_t>& introducedBy) {
        EXPECT_EQ(blocks[at].kind, kind) << at;
        EXPECT_EQ(blocks[at].line, line) << at;
        EXPECT_EQ(blocks[at].text, text) << at;
        EXPECT_EQ(blocks[at].introducedBy, introducedBy) << at;
    };
    is(0, BlockKind::kParagraph, 1, "One line and its second.", {});
    is(1, BlockKind::kHeading, 4, "A heading", {});
    is(2, BlockKind::kParagraph, 5, "Prices, January 2027:", {});
    is(3, BlockKind::kListItem, 6, "Cover is $5 on Fridays", { 2 });
    is(4, BlockKind::kListItem, 8, "after 9 PM", { 2, 3 });
    is(5, BlockKind::kListItem, 9, "Free", { 2 });
    is(6, BlockKind::kParagraph, 11, "A quote.", {});
    is(7, BlockKind::kTableRow, 13, "| Night | Cover, 1/2027 |", {});
    is(8, BlockKind::kTableRow, 15, "| Friday | $5 |", { 7 });
}

TEST(ContentTextBlocksTest, AListIsIntroducedOnlyByWhatIsRightAboveIt) {
    const std::vector<TextBlock> blocks = BlocksOf(
        "January 2027.\n\nSomething else.\n\n- An item\n\n  its second paragraph\n\nAfter it.\n\n***\n- Another");
    ASSERT_EQ(blocks.size(), 6u);
    EXPECT_EQ(blocks[2].introducedBy, std::vector<std::size_t>{ 1 });
    EXPECT_EQ(blocks[3].kind, BlockKind::kListItem);
    EXPECT_EQ(blocks[4].kind, BlockKind::kParagraph);
    EXPECT_EQ(blocks[5].kind, BlockKind::kListItem);
}

TEST(ContentTextBlocksTest, NothingInACodeBlockIsAHeading) {
    const std::vector<TextBlock> blocks = BlocksOf("```\n## Not one\n```\n#hashtag");
    ASSERT_EQ(blocks.size(), 2u);
    EXPECT_EQ(blocks[0].kind, BlockKind::kParagraph);
    EXPECT_EQ(blocks[1].kind, BlockKind::kParagraph);
}

TEST(ContentTextBlocksTest, PlainTextIsWhatAReaderSees) {
    EXPECT_EQ(PlainText("See  **[the [big] site](https://x.org/a_(b))**,\nor `call` _now_."),
              "See the [big] site, or call now.");
    EXPECT_EQ(PlainText("It\xE2\x80\x99" "s \xE2\x80\x9C" "open\xE2\x80\x9D" " 9\xC2\xA0" "PM\xE2\x80\x93" "11&nbsp;PM"),
              "It's \"open\" 9 PM - 11 PM");
    EXPECT_EQ(PlainText("\\$5 snake_case caf\xC3\xA9" " \xE2\x98\x85"), "$5 snake_case caf\xC3\xA9");
}

TEST(ContentTextBlocksTest, WordsAreFoundWholeOnly) {
    EXPECT_TRUE(HasWords("the best bar", "best"));
    EXPECT_TRUE(HasWords("(best)", "best"));
    EXPECT_FALSE(HasWords("bestow", "best"));
    EXPECT_FALSE(HasWords("asbest\xC3\xA9", "best"));
    EXPECT_TRUE(HasWords("costs $5.", "$5"));
    EXPECT_FALSE(HasWords("costs $50", "$5"));
    EXPECT_FALSE(HasWords("costs $5.50", "$5"));
    EXPECT_FALSE(HasWords("at 10:30 PM", "30 PM"));
    // The first is inside a word, the second isn't.
    EXPECT_TRUE(HasWords("$50 or $5", "$5"));
    EXPECT_FALSE(HasWords("anything", ""));
}

TEST(ContentTextBlocksTest, AddressesAndLoneMarksAreNotWords) {
    EXPECT_EQ(WordCount(PlainText("Call [the desk](https://x.org/a b) \xE2\x80\x94" " or see https://x.org/y & www.x.org")), 5);
    EXPECT_EQ(WordCount(""), 0);
}

TEST(ContentTextBlocksTest, FactsThatChangeAreFound) {
    EXPECT_EQ(ChangingFacts("$5 cover, 10% off, 9 PM"),
              (Facts{ "a dollar amount", "a percentage", "a clock time" }));
    for (const char* text : { "20 dollars", "$ 20", "$1,200" }) {
        EXPECT_EQ(ChangingFacts(text), Facts{ "a dollar amount" }) << text;
    }
    EXPECT_EQ(ChangingFacts("12 percent"), Facts{ "a percentage" });
    for (const char* text : { "9pm", "9:30 a.m. daily", "21:00", "9 am - noon", "7 o'clock",
                              "Doors open at noon and close at midnight.", "Midnight", "nine o'clock",
                              "ten PM", "nine-thirty p.m.", "half past nine", "a quarter to 10" }) {
        EXPECT_EQ(ChangingFacts(text), Facts{ "a clock time" }) << text;
    }
    for (const char* text : { "$$", "9 amps", "three nights", "1983", "this afternoon", "half to charity",
                              "ten amps" }) {
        EXPECT_EQ(ChangingFacts(text), Facts{}) << text;
    }
}

TEST(ContentTextBlocksTest, PhonesAndYearsNeedSupportToo) {
    for (const char* text : { "206-555-0100", "(206) 555-0100", "206.555.0100", "2065550100",
                              "Call or text 988 at any hour.", "The 988 Lifeline", "Dial 2-1-1", "call 911.",
                              "Call 555-0100.", "555 0100", "+44 20 7946 0958", "1-800-555-TALK",
                              "Text HOME to 741741", "Call us at 5550100" }) {
        EXPECT_EQ(FactsToSupport(text), Facts{ "a phone number" }) << text;
    }
    for (const char* text : { "est. 1983", "the 1980s", "in 2026." }) {
        EXPECT_EQ(FactsToSupport(text), Facts{ "a year" }) << text;
    }
    EXPECT_EQ(FactsToSupport("$2000"), Facts{ "a dollar amount" });
    for (const char* text : { "12000 people", "1,988 people", "988,000 people", "300 people", "Bus 49",
                              "an 800-page book", "call it 3 times", "98122-1234" }) {
        EXPECT_EQ(FactsToSupport(text), Facts{}) << text;
    }
    EXPECT_EQ(FactsToSupport("$988"), Facts{ "a dollar amount" });
}

TEST(ContentTextBlocksTest, ADateHasItsYear) {
    for (const char* text : { "as of January 2027", "may 2027", "1/2027", "(12/31/2026)" }) {
        EXPECT_TRUE(HasDate(text)) << text;
    }
    for (const char* text : { "January", "January 5", "2027", "13/2027", "1/32/2027", "1/27", "24/7" }) {
        EXPECT_FALSE(HasDate(text)) << text;
    }
}

}  // namespace
}  // namespace Registry
