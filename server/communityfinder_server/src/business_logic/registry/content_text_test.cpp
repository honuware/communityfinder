#include "business_logic/registry/content_text.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace Registry {
namespace {

std::vector<std::string> Targets(const std::string& text) {
    std::vector<std::string> targets;
    for (const TextLink& link : FindLinks(text)) targets.push_back(link.target);
    return targets;
}

TEST(ContentTextTest, FindsEveryKindOfLink) {
    using Strings = std::vector<std::string>;
    EXPECT_EQ(Targets("[a](/guide) and [b](/tips \"A title\")"), (Strings{ "/guide", "/tips" }));
    EXPECT_EQ(Targets("[a](</guide/venues/x>)"), Strings{ "/guide/venues/x" });
    EXPECT_EQ(Targets("[a](https://example.org/a_(b))"), Strings{ "https://example.org/a_(b)" });
    EXPECT_EQ(Targets("[a][ref]\n\n[ref]: /guide/orgs/x"), Strings{ "/guide/orgs/x" });
    EXPECT_EQ(Targets("<a href=\"/guide/places/x\">x</a>"), Strings{ "/guide/places/x" });
    EXPECT_EQ(Targets("See https://example.org/a, or www.example.org."),
              (Strings{ "https://example.org/a", "http://www.example.org" }));
    EXPECT_EQ(Targets("no links [here] (at all)"), Strings{});
}

TEST(ContentTextTest, AnAddressInALinksTextIsNotAnotherLink) {
    using Strings = std::vector<std::string>;
    const Strings site{ "https://www.example.org" };
    for (const char* text : { "See [www.example.org](https://www.example.org).",
                              "[https://www.example.org](https://www.example.org)",
                              "[the [big] site, www.example.org/a](https://www.example.org)",
                              "[the site at\nwww.example.org](https://www.example.org)",
                              "[www.example.org\nis the site](https://www.example.org)" }) {
        EXPECT_EQ(Targets(text), site) << text;
    }
    EXPECT_EQ(Targets("[![www.example.org](/a.png)](https://www.example.org)"),
              (Strings{ "/a.png", "https://www.example.org" }));
    // Beside a link, or with no [ in its paragraph, it's a link of its own.
    EXPECT_EQ(Targets("https://example.org/a [b](/tips) https://example.org/c"),
              (Strings{ "/tips", "https://example.org/a", "https://example.org/c" }));
    EXPECT_EQ(Targets("[a\n\nhttps://example.org/b c](/tips)"), (Strings{ "/tips", "https://example.org/b" }));
}

TEST(ContentTextTest, ALinkKnowsItsLineAndWhetherItIsAnImage) {
    const std::vector<TextLink> links = FindLinks("a\n[b](/guide)\n![c](/photo.png)");
    ASSERT_EQ(links.size(), 2u);
    EXPECT_EQ(links[0].line, 2);
    EXPECT_FALSE(links[0].image);
    EXPECT_EQ(links[1].line, 3);
    EXPECT_TRUE(links[1].image);
}

TEST(ContentTextTest, AnHttpAddressHasASchemeAndAHost) {
    for (const char* good : { "https://example.org", "http://example.org/a?b=c#d",
                              "https://example.org:8080/", "https://a-b.example.org/@name" }) {
        EXPECT_TRUE(IsHttpAddress(good)) << good;
    }
    for (const char* bad : { "", "example.org", "ftp://example.org", "https://", "https://example",
                             "https:///a.b", "https://exa mple.org", "https://a@example.org",
                             "https://.org", "https://a..org", "HTTPS://example.org" }) {
        EXPECT_FALSE(IsHttpAddress(bad)) << bad;
    }
}

TEST(ContentTextTest, KnowsAnEmailAddressFromAProfileAddress) {
    EXPECT_TRUE(HasEmailAddress("write to someone@example.org."));
    EXPECT_TRUE(HasEmailAddress("mailto:a.b+c@example.org"));
    EXPECT_FALSE(HasEmailAddress("https://www.youtube.com/@example.channel"));
    EXPECT_FALSE(HasEmailAddress("meet @ 7, or @example"));
    EXPECT_FALSE(HasEmailAddress("a@b"));
}

TEST(ContentTextTest, ADomainIsMentionedWholeOrWithSomethingUnderIt) {
    for (const char* text : { "https://bad.example/x", "see BAD.example.", "https://www.bad.example",
                              "tickets.bad.example" }) {
        EXPECT_TRUE(MentionsDomain(text, "bad.example", false)) << text;
    }
    for (const char* text : { "notbad.example", "bad.example.org", "bad.examples", "bad example" }) {
        EXPECT_FALSE(MentionsDomain(text, "bad.example", false)) << text;
    }
    EXPECT_FALSE(MentionsDomain("bad.example is parked", "bad.example", true));
    EXPECT_TRUE(MentionsDomain("was https://bad.example", "bad.example", true));
    EXPECT_TRUE(MentionsDomain("was www.bad.example", "bad.example", true));
}

TEST(ContentTextTest, CountsCharactersNotBytes) {
    EXPECT_EQ(CharacterCount("caf\xC3\xA9"), 4u);
    EXPECT_EQ(LinkPath("/events?scene=bear#x"), "/events");
}

}  // namespace
}  // namespace Registry
