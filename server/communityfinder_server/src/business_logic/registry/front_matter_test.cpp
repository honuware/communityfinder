#include "business_logic/registry/front_matter.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace Registry {
namespace {

using List = std::vector<std::string>;

FrontMatter Parse(const std::string& matter) {
    return ParseFrontMatter("---\n" + matter + "---\n\nBody.\n");
}

std::string Text(const FrontMatter& matter, const std::string& key) {
    return std::get<std::string>(matter.values.at(key).data);
}

TEST(FrontMatterTest, ReadsEveryAllowedForm) {
    const FrontMatter matter = Parse(
        "# a comment\n"
        "title: \"Say \\\"hi\\\": a \\\\ guide # 1\"\n"
        "slug: beat-the-freeze\n"
        "\n"
        "date: 2026-12-22\n"
        "address: https://example.org/a#b\n"
        "adult: false\n"
        "draft_word: \"true\"\n"
        "yes: true\n"
        "none: []\n"
        "tags: [bear, \"a, b\", jock]\n"
        "sources:\n"
        "  - https://example.org/study\n"
        "  # between items\n"
        "  - \"two: words\"\n");
    EXPECT_TRUE(matter.problems.empty());
    EXPECT_EQ(Text(matter, "title"), "Say \"hi\": a \\ guide # 1");
    EXPECT_EQ(Text(matter, "slug"), "beat-the-freeze");
    EXPECT_EQ(matter.values.at("slug").line, 4);
    EXPECT_EQ(Text(matter, "date"), "2026-12-22");
    EXPECT_EQ(Text(matter, "address"), "https://example.org/a#b");
    EXPECT_FALSE(std::get<bool>(matter.values.at("adult").data));
    EXPECT_EQ(Text(matter, "draft_word"), "true");
    EXPECT_TRUE(std::get<bool>(matter.values.at("yes").data));
    EXPECT_EQ(std::get<List>(matter.values.at("none").data), List{});
    EXPECT_EQ(std::get<List>(matter.values.at("tags").data), (List{ "bear", "a, b", "jock" }));
    EXPECT_EQ(std::get<List>(matter.values.at("sources").data),
              (List{ "https://example.org/study", "two: words" }));
}

TEST(FrontMatterTest, TheBodyIsWhatFollowsWithItsLine) {
    const FrontMatter matter =
        ParseFrontMatter("---\ntitle: A\n---\n\n\nOne.\n\n---\nTwo.\n\n");
    EXPECT_TRUE(matter.problems.empty());
    // A --- in the body is a rule across the page, not more front matter.
    EXPECT_EQ(matter.body, "One.\n\n---\nTwo.");
    EXPECT_EQ(matter.bodyLine, 6);
}

TEST(FrontMatterTest, AcceptsCrlfAndAByteOrderMark) {
    const FrontMatter matter = ParseFrontMatter(
        "\xEF\xBB\xBF---\r\ntitle: A\r\nsources:\r\n  - b\r\n---\r\nOne.\r\nTwo.\r\n");
    EXPECT_TRUE(matter.problems.empty());
    EXPECT_EQ(Text(matter, "title"), "A");
    EXPECT_EQ(std::get<List>(matter.values.at("sources").data), List{ "b" });
    EXPECT_EQ(matter.body, "One.\nTwo.");
}

TEST(FrontMatterTest, EachForbiddenFormIsAProblemOnItsLine) {
    for (const std::string& line : std::vector<std::string>{
             "nested:\n  key: value", "text: |\n  block", "text: >", "base: &anchor", "use: *anchor",
             "single: 'quoted'", "map: {a: b}", "colon: one: two", "comment: a # b", "ends: this:",
             "open: \"no end", "after: \"a\" b", "escape: \"a\\n\"", "list: [a, b", "list: [a,, b]",
             "list: [a] b", "list: [[a]]", "Title: x", "no colon here", "tight:value", "empty:",
             "tab:\tvalue", "  indented: x", "  - item with no key", "list:\n- not indented",
             "list:\n  -", "tag: !x", "at: @x" }) {
        const FrontMatter matter = Parse("first: a\n" + line + "\n");
        ASSERT_FALSE(matter.problems.empty()) << line;
        // The line itself, or the one under it for a form that takes two.
        EXPECT_GE(matter.problems.front().line, 3) << line;
        EXPECT_LE(matter.problems.front().line, 4) << line;
        EXPECT_EQ(Text(matter, "first"), "a") << line;
    }
}

TEST(FrontMatterTest, ReportsEveryProblem) {
    const FrontMatter matter = Parse("a: 'x'\nb: ok\nb: again\nc:\n");
    ASSERT_EQ(matter.problems.size(), 3u);
    EXPECT_EQ(matter.problems[0].line, 2);
    EXPECT_EQ(matter.problems[1].line, 4);
    EXPECT_NE(matter.problems[1].message.find("a second time"), std::string::npos);
    EXPECT_EQ(matter.problems[2].line, 5);
}

TEST(FrontMatterTest, NeedsBothFences) {
    EXPECT_EQ(ParseFrontMatter("title: A\n---\nBody\n").problems.at(0).line, 1);
    EXPECT_EQ(ParseFrontMatter("").problems.at(0).line, 1);
    const FrontMatter open = ParseFrontMatter("---\ntitle: A\nBody\n");
    EXPECT_NE(open.problems.back().message.find("no second ---"), std::string::npos);
}

}  // namespace
}  // namespace Registry
