#include "business_logic/registry/content_rules.h"

#include <algorithm>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/registry/registry_test_support.h"

namespace Registry {
namespace {

using Files = std::map<std::string, std::string>;
using Lines = std::vector<std::string>;

const std::string kPage = "content/freeze/example.md";
const std::string kRules = "content_rules/a.json";
const std::string kEvidence = "content_evidence/example.json";
const std::string kProfileEvidence = "content_evidence/venue-pony.json";
const std::string kRegistry = "registry/a.json";

// A page and a profile that keep every rule, on line 12 and after.
Files GoodFiles() {
    return {
        { kPage,
          "---\ntitle: \"Example\"\nslug: example\nsection: freeze\nadult: false\n"
          "volatility_tier: annual\nscene_tags: [bear]\nverified_on: 2026-12-22\n"
          "sources: [https://example.org/a]\n---\n\n"
          "Show up three times.\n\n"                  // 12
          "## Where to go\n\n"                        // 14
          "Cover is $5 as of December 2026.\n\n"      // 16
          "## What next\n\n"                          // 18
          "See [Pony](/guide/venues/pony).\n" },      // 20
        { "content/adult/steam-guide.md",
          "---\ntitle: \"Steam\"\nslug: steam-guide\nsection: adult\nadult: true\n"
          "verified_on: 2026-12-22\nsources: [https://example.org/s]\n---\n\nA page.\n" },
        { kRules, R"({
            "pages": [{ "slug": "example", "section": "freeze", "adult": false, "volatility_tier": "annual",
                        "scene_tags": ["bear"], "words": { "min": 10, "max": 30 },
                        "headings": ["Where to go", "What next"], "must_say": ["Three Times"],
                        "must_not_say": ["outside Seattle"], "must_link": ["/guide/venues/pony"],
                        "must_not_link": ["/events", "https://example.net"] }],
            "profiles": [{ "slug": "pony", "words": { "min": 5, "max": 20 }, "must_say": ["patio"],
                           "must_not_say": ["pony.example"] }] })" },
        { kEvidence, R"({ "claims": [{ "text": "Cover is $5", "source": "https://example.org/a",
                                       "read_on": "2026-12-22", "excerpt": "$5 cover" }] })" },
        { kProfileEvidence, R"({ "claims": [{ "text": "Open since 1990", "source": "https://example.org/pony",
                                              "read_on": "2026-12-22", "excerpt": "Since 1990" }] })" },
        { kRegistry, R"({ "venues": [
            { "slug": "pony", "name": "Pony", "city": "Seattle", "verified_on": "2026-12-22",
              "sources": ["https://example.org/pony"], "note": "Read.",
              "profile": { "crowd_vibe": "A small bar with a patio.\n\nOpen since 1990." } },
            { "slug": "steam", "name": "Steam", "city": "Seattle", "verified_on": "2026-12-22",
              "sources": ["https://example.org/s"], "note": "Read.", "profile": { "adult": true } }] })" },
    };
}

// What the whole checker says when one piece of one good file is different.
Lines After(const std::string& file, const std::string& from, const std::string& to) {
    Files files = GoodFiles();
    std::string& text = files.at(file);
    const std::size_t at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    if (at != std::string::npos) text.replace(at, from.size(), to);
    return RegistryTest::ProblemsOf(files);
}

// ... when the page's last paragraph is this.
Lines AfterLast(const std::string& paragraph) {
    return After(kPage, "See [Pony](/guide/venues/pony).",
                 "See [Pony](/guide/venues/pony).\n\n" + paragraph);
}

// ... when there is one more claim, or something else in the evidence.
Lines AfterClaim(const std::string& claim) {
    return After(kEvidence, "\"claims\": [", "\"claims\": [" + claim + ", ");
}

Lines One(const std::string& where, const std::string& message) {
    return { where + ": " + message };
}

TEST(ContentRulesTest, AGoodPageAndProfilePass) {
    EXPECT_EQ(RegistryTest::ProblemsOf(GoodFiles()), Lines{});
}

TEST(ContentRulesTest, ARowNamesAPageOrProfileThatIsThere) {
    EXPECT_EQ(After(kRules, "\"example\"", "\"exampel\""),
              (Lines{ kRules + " pages[0] exampel: slug: there is no page \"exampel\" in content",
                      kEvidence + ": evidence: no rules row is for this file. It's named {slug}.json "
                                  "for a page and venue-{slug}.json for a profile" }));
    const Lines profile = After(kRules, "\"pony\"", "\"pnoy\"");
    ASSERT_EQ(profile.size(), 2u);
    EXPECT_EQ(profile[0], kRules + " profiles[0] pnoy: slug: there is no venue \"pnoy\" with a profile in registry");
}

TEST(ContentRulesTest, APageHasOneRow) {
    EXPECT_EQ(After(kRules, "\"profiles\": [",
                    R"("profiles": [{ "slug": "pony", "words": { "min": 1, "max": 90 } }, )"),
              One(kRules + " profiles[1] pony", "slug: already has rules, in " + kRules + " profiles[0] pony"));
}

TEST(ContentRulesTest, AnUnknownFieldIsAnError) {
    EXPECT_EQ(After(kRules, "\"must_not_say\"", "\"must_not_sya\""),
              One(kRules + " pages[0] example", "must_not_sya: unknown field"));
    EXPECT_EQ(After(kRules, "\"min\": 10", "\"min\": 10, \"least\": 1"),
              One(kRules + " pages[0] example", "words.least: unknown field"));
    EXPECT_EQ(After(kRules, "\"profiles\"", "\"page\": [], \"profiles\""), One(kRules, "page: unknown field"));
    EXPECT_EQ(After(kRules, "\"slug\": \"pony\"", "\"slug\": \"pony\", \"allow_words\": [\"best\"]"),
              One(kRules + " profiles[0] pony", "allow_words: unknown field"));
    EXPECT_EQ(After(kEvidence, "\"claims\"", "\"need_a_person\": [], \"claims\""),
              One(kEvidence, "need_a_person: unknown field"));
    EXPECT_EQ(After(kEvidence, "\"read_on\"", "\"read\": \"x\", \"read_on\""),
              One(kEvidence + " claims[0]", "read: unknown field"));
}

TEST(ContentRulesTest, AWrongTypeIsAnError) {
    const std::string row = kRules + " pages[0] example";
    const auto with = [](const std::string& field) {
        return After(kRules, "\"slug\": \"example\"", "\"slug\": \"example\", " + field);
    };
    EXPECT_EQ(with(R"("allow_words": "best")"), One(row, "allow_words: must be a list of text, none of it blank"));
    EXPECT_EQ(with(R"("allow_words": ["**"])"), One(row, "allow_words: must be a list of text, none of it blank"));
    EXPECT_EQ(with(R"("refresh_first": ["x"])"), One(row, "refresh_first: must be text, and not blank"));
    EXPECT_EQ(with(R"("not_a_bar": {})"), One(row, "not_a_bar: must be a list"));
    EXPECT_EQ(with(R"("not_a_bar": ["pony"])"), One(row + " not_a_bar[0]", "must be an object"));
    EXPECT_EQ(with(R"("wants_links": ["guide/pages/x"])"),
              One(row, "wants_links: \"guide/pages/x\" isn't the address of a page or listing, such as "
                       "/guide/pages/new-to-sober"));
    EXPECT_EQ(After(kRules, "\"adult\": false", "\"adult\": \"no\""), One(row, "adult: must be true or false"));
    EXPECT_EQ(After(kRules, "\"min\": 10", "\"min\": \"10\""), One(row, "words.min: must be a whole number from 1"));
    EXPECT_EQ(After(kRules, "{ \"min\": 10, \"max\": 30 }", "10"), One(row, "words: must be an object"));
    EXPECT_EQ(After(kRules, "\"https://example.net\"", "\"example.net\""),
              One(row, "must_not_link: \"example.net\" must start with /, https:// or http://"));
    EXPECT_EQ(After(kRules, "\"min\": 10", "\"min\": 31").front(), row + ": words: min is more than max");
    EXPECT_EQ(After(kEvidence, "\"$5 cover\"", "\" \""),
              One(kEvidence + " claims[0]", "excerpt: must be text, and not blank"));
    EXPECT_EQ(After(kEvidence, "\"2026-12-22\"", "\"12/22/2026\""),
              One(kEvidence + " claims[0]", "read_on: must be a date, YYYY-MM-DD"));
}

TEST(ContentRulesTest, ARequiredFieldIsRequired) {
    EXPECT_EQ(After(kRules, "\"words\": { \"min\": 10, \"max\": 30 },", ""),
              One(kRules + " pages[0] example", "words: is required"));
    EXPECT_EQ(After(kRules, ", \"max\": 20", ""), One(kRules + " profiles[0] pony", "words.max: is required"));
    EXPECT_EQ(After(kEvidence, "\"source\": \"https://example.org/a\",", ""),
              One(kEvidence + " claims[0]", "source: is required"));
    const Lines noSlug = After(kRules, "\"slug\": \"pony\", ", "");
    ASSERT_EQ(noSlug.size(), 2u);
    EXPECT_EQ(noSlug[0], kRules + " profiles[0]: slug: is required");
}

TEST(ContentRulesTest, InvalidJsonAndEmptyFilesAreErrors) {
    Files files = GoodFiles();
    files["content_rules/b.json"] = "{ nope";
    EXPECT_EQ(RegistryTest::ProblemsOf(files), One("content_rules/b.json", "isn't valid JSON"));
    files["content_rules/b.json"] = "{}";
    EXPECT_EQ(RegistryTest::ProblemsOf(files), One("content_rules/b.json", "has no row in pages or profiles"));
}

TEST(ContentRulesTest, TheFrontMatterEqualsTheRow) {
    EXPECT_EQ(After(kRules, "\"freeze\"", "\"health\""),
              One(kPage + ":4", "section: is \"freeze\", and the rules say \"health\""));
    EXPECT_EQ(After(kRules, "\"adult\": false", "\"adult\": true"),
              One(kPage + ":5", "adult: is false, and the rules say true"));
    EXPECT_EQ(After(kRules, "\"annual\"", "\"monthly\""),
              One(kPage + ":6", "volatility_tier: is \"annual\", and the rules say \"monthly\""));
    EXPECT_EQ(After(kRules, "[\"bear\"]", "[]"), One(kPage + ":7", "scene_tags: is [bear], and the rules say []"));
    EXPECT_EQ(After(kPage, "volatility_tier: annual\n", "# None.\n"),
              One(kPage + ":1", "volatility_tier: is left out, and the rules say \"annual\""));
}

TEST(ContentRulesTest, TheWordCountIsInRange) {
    EXPECT_EQ(After(kRules, "\"min\": 10", "\"min\": 14"),
              One(kPage + ":12", "words: has 13, and the rules say 14 to 30"));
    EXPECT_EQ(After(kRules, "\"max\": 30", "\"max\": 12"),
              One(kPage + ":12", "words: has 13, and the rules say 10 to 12"));
    EXPECT_EQ(After(kRules, "\"min\": 5", "\"min\": 10"),
              One(kRegistry + " venues[0] pony crowd_vibe line 1", "words: has 9, and the rules say 10 to 20"));
    // A reason lets a profile be short, never long or empty.
    EXPECT_EQ(After(kRules, "\"min\": 5", "\"min\": 10 }, \"short_because\": \"One source\", \"words\": { \"min\": 10")
                  .front(),
              kRules + ": gives \"words\" twice in one object");
    EXPECT_EQ(After(kRules, "\"slug\": \"pony\", \"words\": { \"min\": 5",
                    "\"slug\": \"pony\", \"short_because\": \"One source\", \"words\": { \"min\": 10"), Lines{});
    EXPECT_EQ(After(kRules, "\"slug\": \"pony\", \"words\": { \"min\": 5, \"max\": 20",
                    "\"slug\": \"pony\", \"short_because\": \"One source\", \"words\": { \"min\": 5, \"max\": 8"),
              One(kRegistry + " venues[0] pony crowd_vibe line 1", "words: has 9, and the rules say 1 to 8"));
}

TEST(ContentRulesTest, TheHeadingsAreThereInOrder) {
    EXPECT_EQ(After(kRules, "\"What next\"", "\"What then\""),
              One(kPage + ":12", "headings: there is no heading \"What then\""));
    EXPECT_EQ(After(kRules, "[\"Where to go\", \"What next\"]", "[\"What next\", \"Where to go\"]"),
              One(kPage + ":14", "headings: \"Where to go\" must come after \"What next\""));
}

TEST(ContentRulesTest, ItSaysWhatItMustAndNotWhatItMustNot) {
    EXPECT_EQ(After(kRules, "\"Three Times\"", "\"three time\""),
              One(kPage + ":12", "must_say: doesn't say \"three time\""));
    EXPECT_EQ(AfterLast("It's just OUTSIDE **Seattle**."),
              One(kPage + ":22", "must_not_say: says \"outside Seattle\""));
    EXPECT_EQ(After(kRules, "\"patio\"", "\"garden\""),
              One(kRegistry + " venues[0] pony crowd_vibe line 1", "must_say: doesn't say \"garden\""));
    EXPECT_EQ(After(kRegistry, "Open since 1990.", "Open since 1990, at pony.example."),
              One(kRegistry + " venues[0] pony crowd_vibe line 3", "must_not_say: says \"pony.example\""));
}

TEST(ContentRulesTest, ItLinksWhatItMustAndNotWhatItMustNot) {
    EXPECT_EQ(After(kRules, "\"must_link\": [\"/guide/venues/pony\"]", "\"must_link\": [\"https://example.org\"]"),
              One(kPage + ":12", "must_link: nothing links to https://example.org"));
    EXPECT_EQ(AfterLast("See [all](/events?scene=bear)."), One(kPage + ":22", "must_not_link: links to /events"));
    EXPECT_EQ(AfterLast("See [all](/events/calendar)."),
              One(kPage + ":22", "must_not_link: links to /events (/events/calendar)"));
    EXPECT_EQ(AfterLast("See [it](http://www.example.net/x)."),
              One(kPage + ":22", "must_not_link: links to https://example.net (//example.net/x)"));
    // A site's address with no path is met by any page of it, not by another site.
    Files files = GoodFiles();
    std::string& rules = files.at(kRules);
    rules.replace(rules.find("\"/guide/venues/pony\""), 20, "\"https://example.org\"");
    files.at(kPage) += "\nRead [the study](https://example.org/study).\n";
    EXPECT_EQ(RegistryTest::ProblemsOf(files), Lines{});
}

TEST(ContentRulesTest, WhatMustNotBeLinkedIsThere) {
    const auto with = [](const std::string& address) {
        return After(kRules, "\"must_not_link\": [", "\"must_not_link\": [\"" + address + "\", ");
    };
    const std::string row = kRules + " pages[0] example";
    EXPECT_EQ(with("/guide/venues/steeam"),
              One(row, "must_not_link: /guide/venues/steeam isn't a venue with a profile in these files"));
    EXPECT_EQ(with("/guide/sections/adlut"), One(row, "must_not_link: /guide/sections/adlut isn't a guide section"));
    EXPECT_EQ(with("/guied/"), One(row, "must_not_link: /guied/ isn't a page on the site"));
    for (const std::string good : { "/guide/venues/steam", "/guide/pages/", "/guide/orgs/", "/tips" }) {
        EXPECT_EQ(with(good), Lines{}) << good;
    }
    // A folder forbids everything in it.
    EXPECT_EQ(with("/guide/"), One(kPage + ":20", "must_not_link: links to /guide/ (/guide/venues/pony)"));
}

TEST(ContentRulesTest, NoImageHtmlOrOddLink) {
    EXPECT_EQ(AfterLast("![A bar](https://example.org/x.jpg)"), One(kPage + ":22", "images: has an image"));
    EXPECT_EQ(AfterLast("One<br>two"), One(kPage + ":22", "html: has HTML (br)"));
    EXPECT_EQ(AfterLast("One\ntwo <!-- hidden -->"), One(kPage + ":23", "html: has HTML (!-- hidden --)"));
    EXPECT_EQ(AfterLast("I <3 it: <https://example.org/x>"), Lines{});
    EXPECT_EQ(AfterLast("[Call](tel:988)"),
              One(kPage + ":22", "links: \"tel:988\" must start with https:// or http://, or with / for this site"));
    EXPECT_EQ(AfterLast("[Pony](guide/venues/pony)").size(), 1u);
    EXPECT_EQ(AfterLast("See www.example.org").size(), 1u);
    EXPECT_EQ(AfterLast("[x]: /guide/venues/pony"),
              One(kPage + ":22", "links: has a link's address on a line of its own. Write each link as [text](address)"));
}

TEST(ContentRulesTest, ALinksTextCanBeAnAddress) {
    for (const char* text : { "See [www.example.org](https://www.example.org).",
                              "[https://example.org](https://example.org)",
                              "See [the site,\nwww.example.org](https://www.example.org)." }) {
        EXPECT_EQ(AfterLast(text), Lines{}) << text;
    }
    // Where it goes is still checked, on its own line.
    EXPECT_EQ(AfterLast("See [the site,\nwww.example.org](www.example.org)."),
              One(kPage + ":23", "links: \"www.example.org\" must start with https:// or http://, or with / "
                                 "for this site"));
}

TEST(ContentRulesTest, WordsThatDateOrRankNeedAReason) {
    for (const std::string word : { "newest", "recently", "currently", "best", "notorious", "vibrant",
                                    "hidden gem", "must-visit", "iconic" }) {
        EXPECT_EQ(AfterLast("It's " + word + "."),
                  One(kPage + ":22", "allow_words: says \"" + word + "\", which needs a reason to be here. "
                                     "Reword it, or list it in allow_words")) << word;
        Files files = GoodFiles();
        files.at(kPage) += "\nIt's " + word + ".\n";
        std::string& rules = files.at(kRules);
        rules.replace(rules.find("\"slug\""), 0, "\"allow_words\": [\"" + word + "\"], ");
        EXPECT_EQ(RegistryTest::ProblemsOf(files), Lines{}) << word;
    }
    EXPECT_EQ(AfterLast("A Must Visit.").size(), 1u);
    EXPECT_EQ(AfterLast("Bestow it."), Lines{});
    EXPECT_EQ(After(kPage, "\"Example\"", "\"The best example\"").size(), 1u);
    EXPECT_EQ(After(kRegistry, "A small bar", "A vibrant bar").size(), 1u);
}

TEST(ContentRulesTest, WhatChangesHasADate) {
    // The claim rule speaks up too; EveryFactHasAClaim has that one.
    const auto dateProblem = [](const Lines& lines) {
        Lines dates;
        for (const std::string& line : lines) {
            if (line.find(": date: ") != std::string::npos) dates.push_back(line);
        }
        return dates;
    };
    for (const auto& [text, fact] : { std::pair<std::string, std::string>{ "Cover is $5.", "a dollar amount" },
                                      { "Half is 50%.", "a percentage" }, { "Go at 9 PM.", "a clock time" },
                                      { "Doors open at noon and close at midnight.", "a clock time" } }) {
        EXPECT_EQ(dateProblem(AfterLast(text)),
                  One(kPage + ":22", "date: \"" + text + "\" has " + fact + " and no date. Add one (January 2027, "
                                     "1/2027 or 1/15/2027) there, in the line above its list, or in its "
                                     "table's heading row"));
    }
    for (const char* text : { "Cover is $5 (12/2026).", "As of December 2026:\n\n- Cover is $5\n- Doors at 9 PM",
                              "| Night | December 2026 |\n|---|---|\n| Friday | $5 |" }) {
        EXPECT_EQ(dateProblem(AfterLast(text)), Lines{}) << text;
    }
    // A date somewhere else isn't one.
    EXPECT_EQ(dateProblem(AfterLast("December 2026.\n\nNow:\n\n- Cover is $5")).size(), 1u);
    EXPECT_EQ(dateProblem(AfterLast("December 2026.\n\n| Night | Cover |\n|---|---|\n| Friday | $5 |")).size(), 1u);
}

TEST(ContentRulesTest, NothingLinksIntoTheAdultSectionButOneParagraph) {
    for (const std::string address : { "/guide/venues/steam", "/guide/pages/steam-guide",
                                       "https://www.example.com/guide/venues/steam/" }) {
        EXPECT_EQ(AfterLast("See [it](" + address + ")."),
                  One(kPage + ":22", "adult: links to " + address + ", which is 18+, and this isn't. Link "
                                     "/guide/sections/adult in a paragraph of its own"));
    }
    EXPECT_EQ(AfterLast("There's [more for adults](/guide/sections/adult)."), Lines{});
    const Lines shared = One(kPage + ":22", "adult: /guide/sections/adult can only be linked from a paragraph "
                                            "with no other link");
    EXPECT_EQ(AfterLast("[More](/guide/sections/adult)"), Lines{});
    EXPECT_EQ(AfterLast("- [More](/guide/sections/adult)"), shared);
    EXPECT_EQ(AfterLast("[More](/guide/sections/adult) and [Pony](/guide/venues/pony)"), shared);
    // An 18+ page may.
    Files files = GoodFiles();
    files.at("content/adult/steam-guide.md") += "\nSee [it](/guide/venues/steam).\n";
    std::string& rules = files.at(kRules);
    rules.replace(rules.find("\"pages\": ["), 10, R"("pages": [{ "slug": "steam-guide", "words": { "min": 1, "max": 9 } }, )");
    files["content_evidence/steam-guide.json"] =
        R"({ "claims": [{ "text": "A page", "source": "https://example.org/s", "read_on": "2026-12-22", "excerpt": "x" }] })";
    EXPECT_EQ(RegistryTest::ProblemsOf(files), Lines{});
}

TEST(ContentRulesTest, AVenueThatIsNotABarIsThere) {
    EXPECT_EQ(After(kRules, "\"slug\": \"example\"",
                    R"("slug": "example", "not_a_bar": [{ "slug": "pony", "reason": "r" }, { "slug": "pnoy", "reason": "r" }])"),
              One(kRules + " pages[0] example not_a_bar[1]", "not_a_bar: there is no venue \"pnoy\" with a profile"));
}

TEST(ContentRulesTest, EvidenceIsThereAndNotEmpty) {
    Files files = GoodFiles();
    files.erase(kEvidence);
    files.erase(kProfileEvidence);
    EXPECT_EQ(RegistryTest::ProblemsOf(files),
              (Lines{ kPage + ":12: evidence: there is no " + kEvidence,
                      kRegistry + " venues[0] pony crowd_vibe line 1: evidence: there is no " + kProfileEvidence }));
    files = GoodFiles();
    files.at(kEvidence) = R"({ "claims": [] })";
    EXPECT_EQ(RegistryTest::ProblemsOf(files),
              (Lines{ kEvidence + ": claims: is empty. List each fact the text states, with its source",
                      kPage + ":16: claims: \"Cover is $5 as of December 2026.\" has a dollar amount, a year, "
                              "and no claim in " + kEvidence + " is in it" }));
}

TEST(ContentRulesTest, AClaimIsOnThePageFromItsSourceInAShortExcerpt) {
    const std::string at = kEvidence + " claims[0]";
    const auto claim = [](const std::string& text, const std::string& source, const std::string& readOn,
                          const std::string& excerpt) {
        return AfterClaim(R"({ "text": ")" + text + R"(", "source": ")" + source + R"(", "read_on": ")" + readOn
                          + R"(", "excerpt": ")" + excerpt + "\" }");
    };
    const std::string source = "https://example.org/a";
    EXPECT_EQ(claim("See Pony.", source, "2026-12-22", "x"), Lines{});
    EXPECT_EQ(claim("Cover is $50", source, "2026-12-22", "x"),
              One(at, "text: \"Cover is $50\" isn't in example word for word, inside one paragraph, list item or "
                      "table row"));
    EXPECT_EQ(claim("cover is", source, "2026-12-22", "x").size(), 1u);
    EXPECT_EQ(claim("See Pony", "https://example.org/b", "2026-12-22", "x"),
              One(at, "source: https://example.org/b isn't in the sources of example"));
    std::string excerpt = "w";
    for (int i = 1; i < 40; ++i) excerpt += " w";
    EXPECT_EQ(claim("See Pony", source, "2026-12-22", excerpt), Lines{});
    EXPECT_EQ(claim("See Pony", source, "2026-12-22", excerpt + " w"),
              One(at, "excerpt: has 41 words, and 40 is the most"));
    EXPECT_EQ(claim("See Pony", source, "2026-12-08", "x"), Lines{});
    EXPECT_EQ(claim("See Pony", source, "2026-12-07", "x"),
              One(at, "read_on: 2026-12-07 is more than 14 days before the verified_on of example, 2026-12-22"));
}

TEST(ContentRulesTest, EveryFactHasAClaim) {
    for (const auto& [text, fact] : { std::pair<std::string, std::string>{ "Call 206-555-0100.", "a phone number" },
                                      { "Call or text 988 at any hour.", "a phone number" },
                                      { "Call 555-0100.", "a phone number" },
                                      { "Doors open at noon, 12/2026.", "a clock time, a year" },
                                      { "Open since 1983.", "a year" },
                                      { "Half is 50%, 12/2026.", "a percentage, a year" },
                                      { "Go at 9 PM, 12/2026.", "a clock time, a year" } }) {
        EXPECT_EQ(AfterLast(text), One(kPage + ":22", "claims: \"" + text + "\" has " + fact + ", and no claim in "
                                                          + kEvidence + " is in it"));
    }
    EXPECT_EQ(After(kRegistry, "with a patio.", "with a patio, for $5 in 12/2026.").size(), 1u);
}

TEST(ContentRulesTest, VerifiedOnIsTheLatestReading) {
    EXPECT_EQ(After(kPage, "verified_on: 2026-12-22", "verified_on: 2026-12-23"),
              One(kPage + ":12", "verified_on: is 2026-12-23, and the latest read_on is 2026-12-22"));
    EXPECT_EQ(After(kProfileEvidence, "2026-12-22", "2026-12-21"),
              One(kRegistry + " venues[0] pony crowd_vibe line 1",
                  "verified_on: is 2026-12-22, and the latest read_on is 2026-12-21"));
}

TEST(ContentRulesTest, WhatNeedsAPersonSaysWhatWhoAndHow) {
    for (const std::string field : { "what", "who", "how" }) {
        std::string entry = R"({ "what": "Open?", "who": "A curator", "how": "Call" })";
        const std::size_t value = entry.find(": \"", entry.find("\"" + field + "\"")) + 3;
        entry.replace(value, entry.find('"', value) - value, "");
        EXPECT_EQ(After(kEvidence, "\"claims\"", "\"needs_a_person\": [" + entry + "], \"claims\""),
                  One(kEvidence + " needs_a_person[0]", field + ": must be text, and not blank"));
    }
}

TEST(ContentRulesTest, NoEmailAddressInTheRulesOrTheEvidence) {
    EXPECT_EQ(After(kEvidence, "\"$5 cover\"", "\"$5 cover, ask door@example.org\""),
              One(kEvidence + " claims[0]", "excerpt: has an email address"));
    EXPECT_EQ(After(kEvidence, "\"claims\"",
                    R"("needs_a_person": [{ "what": "Open?", "who": "A curator", "how": "Write to a.person@example.org" }], "claims")"),
              One(kEvidence + " needs_a_person[0]", "how: has an email address"));
    EXPECT_EQ(After(kRules, "\"slug\": \"example\"",
                    R"("slug": "example", "refresh_first": "Ask a.person@example.org")"),
              One(kRules + " pages[0]", "refresh_first: has an email address"));
    EXPECT_EQ(After(kRules, "[\"outside Seattle\"", "[\"door@example.org\", \"outside Seattle\""),
              One(kRules + " pages[0]", "must_not_say: has an email address"));
    // Not only in the fields there are.
    EXPECT_EQ(After(kEvidence, "\"claims\"", "\"by\": \"a.person@example.org\", \"claims\""),
              (Lines{ kEvidence + ": by: unknown field", kEvidence + ": by: has an email address" }));
}

TEST(ContentRulesTest, EveryFailureIsReportedAtOnce) {
    Files files = GoodFiles();
    files.at(kPage) += "\n<b>The best</b> bar has [a map](/events) for $9.\n";
    files.at(kProfileEvidence) = R"({ "claims": [] })";
    const Lines problems = RegistryTest::ProblemsOf(files);
    for (const char* rule : { "allow_words: ", "html: ", "must_not_link: ", "date: ", "claims: is empty",
                              "claims: \"<b>The best" }) {
        EXPECT_EQ(std::count_if(problems.begin(), problems.end(), [&](const std::string& line) {
            return line.find(": " + std::string(rule)) != std::string::npos;
        }), 1) << rule;
    }
    EXPECT_EQ(problems.size(), 7u);  // the last is Pony's year, which has no claim now
}

TEST(ContentRulesTest, APageWithoutARowIsNotHeldToThem) {
    Files files = GoodFiles();
    for (const std::string& file : { kRules, kEvidence, kProfileEvidence }) files.erase(file);
    files.at(kPage) += "\nThe best cover is $9.\n";
    EXPECT_EQ(RegistryTest::ProblemsOf(files), Lines{});
}

TEST(ContentRulesTest, TheReportListsWhatAPersonShouldDo) {
    Files files = GoodFiles();
    std::string& rules = files.at(kRules);
    rules.replace(rules.find("\"slug\""), 0,
                  "\"refresh_first\": \"the cover\", \"wants_links\": [\"/guide/venues/steam\", "
                  "\"/guide/venues/pony\", \"/guide/pages/not-yet\"], ");
    std::string& evidence = files.at(kProfileEvidence);
    evidence.replace(evidence.find("\"claims\""), 0,
                     R"("needs_a_person": [{ "what": "Is it open?", "who": "A curator", "how": "Call" }], )");
    EXPECT_EQ(RegistryTest::ProblemsOf(files), Lines{});

    std::ostringstream output;
    PrintContentReport(ContentReportOf(RegistryTest::ReadFiles(files)), output);
    // Pony is linked already, and not-yet isn't there.
    EXPECT_EQ(output.str(),
              "Needs a person: 1\n  venue-pony: Is it open? | Who: A curator | How: Call\n"
              "Re-check first: 1\n  example: the cover\n"
              "Links waiting for a page that now exists: 1\n  example: /guide/venues/steam\n"
              "Pages with no rules: 1\n  steam-guide (content/adult/steam-guide.md)\n");
}

TEST(ContentRulesTest, RowsAndKeysAreListed) {
    const RegistryFiles files = RegistryTest::ReadFiles(GoodFiles());
    const std::vector<ContentRulesRow> rows = ContentRulesRows(files);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_FALSE(rows[0].profile);
    EXPECT_EQ(rows[0].slug, "example");
    EXPECT_TRUE(rows[1].profile);
    EXPECT_EQ(rows[1].where, kRules + " profiles[0] pony");
    const std::vector<std::string> keys = ContentCheckKeys();
    for (const char* key : { "pages", "wants_links", "short_because", "excerpt", "how" }) {
        EXPECT_EQ(std::count(keys.begin(), keys.end(), key), 1) << key;
    }
    EXPECT_EQ(CheckContentRules(files).size(), 0u);
}

}  // namespace
}  // namespace Registry
