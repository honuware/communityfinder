#include "business_logic/registry/registry_checker.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/registry/registry_test_support.h"
#include "db_schema/make_database_info.h"

namespace Registry {
namespace {

using Lines = std::vector<std::string>;
using RegistryTest::ProblemsOf;

// What every good listing row has, ahead of its own keys.
std::string Checked(const std::string& slug) {
    return R"("slug": ")" + slug
        + R"(", "verified_on": "2026-12-22", "sources": ["https://example.org/a"], "note": "n", )";
}

std::string Venue(const std::string& more, const std::string& slug = "example-tavern") {
    return "{" + Checked(slug) + R"("name": ")" + slug + R"(", "city": "Seattle")"
        + (more.empty() ? "" : ", " + more) + "}";
}

std::string Organization(const std::string& more) {
    return "{" + Checked("example-league") + R"("name": "Example League", "org_kind": "recovery")"
        + (more.empty() ? "" : ", " + more) + "}";
}

std::string Service(const std::string& more) {
    return "{" + Checked("example-clinic") + R"("name": "Example Clinic")" + ", " + more + "}";
}

std::string Series(const std::string& more, const std::string& slug = "example-night") {
    return "{" + Checked(slug) + R"("title": "Example Night")" + (more.empty() ? "" : ", " + more) + "}";
}

std::string Source(const std::string& more, const std::string& slug = "example-calendar") {
    return "{" + Checked(slug) + R"("name": "Example Calendar", "kind": "ics_feed")"
        + (more.empty() ? "" : ", " + more) + "}";
}

// The problems of one file holding `array`: [rows], without the file's name.
Lines RowProblems(const std::string& array, const std::string& rows, const std::string& more = "") {
    Lines lines = ProblemsOf(std::map<std::string, std::string>{
        { "registry/a.json", "{\"" + array + "\": [" + rows + "]" + more + "}" } });
    for (std::string& line : lines) {
        if (line.starts_with("registry/a.json ")) line = line.substr(16);
    }
    return lines;
}

std::string PageText(const std::string& body, const std::string& matter = "") {
    return "---\ntitle: Example page\nslug: example-page\nsection: freeze\n"
           "verified_on: 2026-12-22\nsources: [https://example.org/a]\n" + matter + "---\n" + body + "\n";
}

Lines PageProblems(const std::string& body, const std::string& matter = "") {
    return ProblemsOf(std::map<std::string, std::string>{
        { "content/freeze/example-page.md", PageText(body, matter) } });
}

TEST(RegistryCheckerTest, TheGoodFixtureHasNoProblems) {
    EXPECT_EQ(ProblemsOf(ReadRegistryFiles(RegistryTest::FixtureFolder("good"))), Lines{});
}

// Every problem, not the first.
TEST(RegistryCheckerTest, TheBadFixtureReportsEachOfItsProblemsInOneRun) {
    EXPECT_EQ(ProblemsOf(ReadRegistryFiles(RegistryTest::FixtureFolder("bad"))), (Lines{
        "registry/not-json.json: isn't valid JSON",
        "registry/listings.json venues[0] example-tavern: unknown key \"colour\"",
        "registry/listings.json venues[0] example-tavern: neighborhood \"cap-hill\" isn't a "
            "neighborhood slug",
        "registry/listings.json venues[1] example-gone-bar: sources has blocked.example.net, a "
            "blocked domain",
        "registry/listings.json venues[1] example-gone-bar: is closed, so it needs "
            "\"profile.closure_note\"",
        "registry/listings.json organizations[0] Example League: org_kind \"team\" isn't one of "
            "sports-league, chorus-performance, club-hobby, recovery, faith, professional, "
            "community-support, social-meetup",
        "registry/listings.json organizations[0] Example League: slug \"Example League\" isn't "
            "kebab-case (a-z, 0-9 and single hyphens)",
        "registry/listings.json organizations[0] Example League: needs \"verified_on\", unless its "
            "status is unverified",
        "registry/listings.json event_sources[0] example-calendar: venue \"example-nowhere\" isn't "
            "a venue in these files",
        "content/adult/example-adult.md:6: sources needs at least one address",
        "content/adult/example-adult.md:1: is in the adult section, so it needs adult: true",
        "content/freeze/example-page.md:2: has a value with \": \", \" #\", a bracket or a quote in "
            "it; put it in double quotes",
        "content/freeze/example-page.md:1: needs \"title\"",
        "content/freeze/example-page.md:10: links to /guide/venues/example-nowhere, which isn't a "
            "venue with a profile in these files",
    }));
}

TEST(RegistryCheckerTest, ARowNeedsItsRequiredKeys) {
    EXPECT_EQ(RowProblems("venues", "{}"), (Lines{
        "venues[0]: needs \"slug\"", "venues[0]: needs \"note\"", "venues[0]: needs \"name\"",
        "venues[0]: needs \"city\"",
        "venues[0]: needs \"verified_on\", unless its status is unverified" }));
    EXPECT_EQ(RowProblems("scene_links", "{}").size(), 5u);
    EXPECT_EQ(RowProblems("left_out", "{}").size(), 5u);
    EXPECT_EQ(RowProblems("blocked_domains", "{}").size(), 2u);
}

TEST(RegistryCheckerTest, AnUnknownKeyIsNamedAtEveryLevel) {
    EXPECT_EQ(RowProblems("venues", Venue(R"("profile": {"mood": "x", "links": [{"label": "a",
                                             "platform": "website", "url": "https://example.org", "icon": "x"}]})")),
              (Lines{ "venues[0] example-tavern: unknown key \"profile.links[0].icon\"",
                      "venues[0] example-tavern: unknown key \"profile.mood\"" }));
    // Trusting a source is a person's choice, in the editor.
    EXPECT_EQ(RowProblems("event_sources", Source(R"("auto_approve": true)")),
              Lines{ "event_sources[0] example-calendar: unknown key \"auto_approve\"" });
}

TEST(RegistryCheckerTest, EachValueMustBeItsKind) {
    const std::map<std::string, std::string> wrong{
        { R"("description": 5)", "description must be text" },
        { R"("description": " ")", "description is empty; leave the key out" },
        { R"("description": "NULL")", "description can't be exactly \"NULL\"" },
        { R"("url": "example.org")", "url \"example.org\" isn't an http(s) address" },
        { R"("latitude": "47.6", "longitude": 1)", "latitude must be a number" },
        { R"("latitude": 147.6, "longitude": 1)", "latitude is out of range" },
        { R"("latitude": 47.6)", "needs both latitude and longitude, or neither" },
        { R"("profile": [])", "profile must be an object" },
        { R"("profile": {"adult": "yes"})", "profile.adult must be true or false" },
        { R"("profile": {"links": {}})", "profile.links must be a list" },
        { R"("profile": {"links": ["x"]})", "profile.links[0] must be an object" },
        { R"("profile": {"scene_tags": "bear"})", "profile.scene_tags must be a list" },
        { R"("profile": {"scene_tags": ["bear", "bear"]})", "profile.scene_tags has \"bear\" twice" },
        { R"("profile": {"price_band": "$$$$"})", "profile.price_band \"$$$$\" isn't one of $, $$, $$$" },
        { R"("profile": {"verified_on": "2026-02-30"})",
          "profile.verified_on \"2026-02-30\" isn't a date (YYYY-MM-DD)" },
        { R"("profile": {"verified_on": "2026-12-24"})", "profile.verified_on 2026-12-24 is in the future" },
    };
    for (const auto& [more, message] : wrong) {
        EXPECT_EQ(RowProblems("venues", Venue(more)), Lines{ "venues[0] example-tavern: " + message });
    }
}

TEST(RegistryCheckerTest, AFixedListsValuesAreTheDatabasesOwn) {
    EXPECT_EQ(RowProblems("venues", Venue(R"("status": "shut")")),
              Lines{ "venues[0] example-tavern: status \"shut\" isn't one of open, closed, moved, "
                     "seasonal, unverified" });
    EXPECT_EQ(RowProblems("venues", Venue(R"("profile": {"volatility_tier": "daily"})")).size(), 1u);
    EXPECT_EQ(RowProblems("organizations", Organization(R"("links": [{"label": "a", "platform":
                                               "myspace", "url": "https://example.org"}])")).size(), 1u);
    EXPECT_EQ(PageProblems("Body", "volatility_tier: daily\n").size(), 1u);
}

TEST(RegistryCheckerTest, SlugsOfTheVocabularyMustBeSeeded) {
    EXPECT_EQ(RowProblems("venues", Venue(R"("neighborhood": "mars", "profile": {"scene_tags": ["x"]})")),
              (Lines{ "venues[0] example-tavern: profile.scene_tags \"x\" isn't a scene slug",
                      "venues[0] example-tavern: neighborhood \"mars\" isn't a neighborhood slug" }));
    EXPECT_EQ(RowProblems("series", Series(R"("categories": ["x"])")),
              Lines{ "series[0] example-night: categories \"x\" isn't a category slug" });
    EXPECT_EQ(PageProblems("Body", "scene_tags: [x]\n"),
              Lines{ "content/freeze/example-page.md:7: scene_tags \"x\" isn't a scene slug" });
    EXPECT_EQ(RowProblems("scene_links", R"({"scene": "x", "label": "a", "platform": "website",
                                             "url": "https://example.org", "verified_on": "2026-12-22"})"),
              Lines{ "scene_links[0] x: scene \"x\" isn't a scene slug" });
}

TEST(RegistryCheckerTest, VerifiedAndSourcesGoTogether) {
    const std::string bare = R"("slug": "x", "name": "x", "city": "Seattle", "note": "n")";
    EXPECT_EQ(RowProblems("venues", "{" + bare + R"(, "status": "unverified"})"), Lines{});
    EXPECT_EQ(RowProblems("venues", "{" + bare + R"(, "verified_on": "2026-12-22"})"),
              Lines{ "venues[0] x: has verified_on but no sources" });
    // An event source has no status, so it can't be unverified.
    EXPECT_EQ(RowProblems("event_sources", R"({"slug": "x", "name": "x", "kind": "social", "note": "n"})"),
              Lines{ "event_sources[0] x: needs \"verified_on\"" });
}

TEST(RegistryCheckerTest, AVenueIsReferredToByItsSlugFromAnyFile) {
    EXPECT_EQ(ProblemsOf(std::map<std::string, std::string>{
                  { "registry/a.json", "{\"series\": [" + Series(R"("venue": "example-tavern")") + "]}" },
                  { "registry/b.json", "{\"venues\": [" + Venue("") + "]}" } }),
              Lines{});
    EXPECT_EQ(RowProblems("series", Series(R"("venue": "example-tavern")")).size(), 1u);
}

TEST(RegistryCheckerTest, AVideoMustBeWrittenAsTheDatabaseKeepsIt) {
    EXPECT_EQ(RowProblems("series", Series(R"("video_url": "https://vimeo.com/123")")), Lines{});
    EXPECT_EQ(RowProblems("series", Series(R"("video_url": "https://youtu.be/lVhJ_A8XUgc")")),
              Lines{ "series[0] example-night: video_url must be written "
                     "https://www.youtube.com/watch?v=lVhJ_A8XUgc" });
    EXPECT_EQ(RowProblems("series", Series(R"("video_url": "https://example.org/v")")).size(), 1u);
}

TEST(RegistryCheckerTest, AClosedListingTellsItsStory) {
    EXPECT_EQ(RowProblems("venues", Venue(R"("status": "closed", "profile": {})")),
              Lines{ "venues[0] example-tavern: is closed, so it needs \"profile.closure_note\"" });
    EXPECT_EQ(RowProblems("venues", Venue(R"("status": "closed")")), Lines{});
    EXPECT_EQ(RowProblems("organizations", Organization(R"("status": "closed")")),
              Lines{ "organizations[0] example-league: is closed, so it needs \"closure_note\"" });
}

TEST(RegistryCheckerTest, OnlyAnEverydayServiceIsNotHealth) {
    const std::string everyday = R"("service_kind": "everyday-service")";
    const std::string prep = R"("service_kind": "prep")";
    EXPECT_EQ(RowProblems("services", Service(everyday + R"(, "is_health": false)")), Lines{});
    EXPECT_EQ(RowProblems("services", Service(prep)), Lines{});
    // Left out, the column's default is true.
    EXPECT_EQ(RowProblems("services", Service(everyday)),
              Lines{ "services[0] example-clinic: is_health must be false for everyday-service" });
    EXPECT_EQ(RowProblems("services", Service(prep + R"(, "is_health": false)")),
              Lines{ "services[0] example-clinic: is_health must be true for prep" });
}

TEST(RegistryCheckerTest, ADescriptionIsAtMostSixHundredCharacters) {
    std::string longest;
    for (int i = 0; i < 600; ++i) longest += "\xC3\xA9";
    EXPECT_EQ(RowProblems("venues", Venue(R"("description": ")" + longest + "\"")), Lines{});
    EXPECT_EQ(RowProblems("venues", Venue(R"("description": ")" + longest + "a\"")),
              Lines{ "venues[0] example-tavern: description is 601 characters; the most is 600" });
}

TEST(RegistryCheckerTest, NothingLinksToABlockedDomain) {
    const std::string blocked = R"(, "blocked_domains": [{"domain": "bad.example", "reason": "r"}])";
    EXPECT_EQ(RowProblems("venues", Venue(R"("url": "https://www.bad.example/x")"), blocked),
              Lines{ "venues[0] example-tavern: url has bad.example, a blocked domain" });
    // A note may say what happened to it, without linking it.
    const std::string left = R"({"kind": "venues", "slug": "x", "name": "x", "checked_on": "2026-12-22", "reason": )";
    EXPECT_EQ(RowProblems("left_out", left + R"("bad.example is parked"})", blocked), Lines{});
    EXPECT_EQ(RowProblems("left_out", left + R"("https://bad.example is parked"})", blocked).size(), 1u);
    EXPECT_EQ(ProblemsOf(std::map<std::string, std::string>{
                  { "registry/a.json", "{" + blocked.substr(2) + "}" },
                  { "content/freeze/example-page.md", PageText("One.\nSee bad.example.") } }),
              Lines{ "content/freeze/example-page.md:9: has bad.example, a blocked domain" });
    EXPECT_EQ(RowProblems("blocked_domains", R"({"domain": "https://Bad.example/", "reason": "r"})").size(), 1u);
}

TEST(RegistryCheckerTest, NoEmailAddressAnywhere) {
    const std::string address = std::string("someone") + "@" + "example.org";
    EXPECT_EQ(RowProblems("venues", Venue(R"("profile": {"crowd_vibe": "ask )" + address + "\"}")),
              Lines{ "venues[0] example-tavern: profile.crowd_vibe has an email address" });
    EXPECT_EQ(PageProblems("One.\n\nWrite to " + address + "."),
              Lines{ "content/freeze/example-page.md:10: has an email address" });
    EXPECT_EQ(PageProblems("One.", "note: ask " + address + "\n"),
              Lines{ "content/freeze/example-page.md:7: note has an email address" });
}

TEST(RegistryCheckerTest, ASlugIsUsedOnceAndNotAlsoLeftOut) {
    EXPECT_EQ(RowProblems("series", Series("") + "," + Series("")),
              Lines{ "series[1] example-night: slug \"example-night\" is already used by "
                     "registry/a.json series[0] example-night" });
    EXPECT_EQ(RowProblems("venues", Venue(""), R"(, "left_out": [{"kind": "venues", "slug":
                  "example-tavern", "name": "x", "reason": "r", "checked_on": "2026-12-22"}])"),
              Lines{ "left_out[0] example-tavern: is left out of venues and entered in it too" });
    // The same slug of another kind is another thing.
    EXPECT_EQ(RowProblems("venues", Venue(""), R"(, "left_out": [{"kind": "places", "slug":
                  "example-tavern", "name": "x", "reason": "r", "checked_on": "2026-12-22"}])"),
              Lines{});
    EXPECT_EQ(RowProblems("left_out", R"({"kind": "pages", "slug": "x", "name": "x", "reason": "r",
                                          "checked_on": "2026-12-22"})").size(), 1u);
}

// The loader matches these without a slug, so it would skip the second as "already
// there" and nobody would know.
TEST(RegistryCheckerTest, TwoRowsTheLoaderCouldNotTellApartAreAProblem) {
    std::string second = Venue("", "example-other");
    second.replace(second.find(R"("name": "example-other")"), 23, R"("name": "EXAMPLE-TAVERN")");
    EXPECT_EQ(RowProblems("venues", Venue("") + "," + second).size(), 1u);
    EXPECT_EQ(RowProblems("event_sources", Source("") + "," + Source("", "example-second")).size(), 1u);
    const std::string link = R"({"scene": "bear", "label": "a", "platform": "website",
                                 "url": "https://example.org", "verified_on": "2026-12-22"})";
    EXPECT_EQ(RowProblems("scene_links", link + "," + link).size(), 1u);
}

TEST(RegistryCheckerTest, APagesAddressMatchesItsFrontMatter) {
    const std::map<std::string, std::string> misplaced{
        { "content/health/other-page.md", PageText("Body") } };
    EXPECT_EQ(ProblemsOf(misplaced), (Lines{
        "content/health/other-page.md:3: slug \"example-page\" doesn't match the file, which says "
            "\"other-page\"",
        "content/health/other-page.md:4: section \"freeze\" doesn't match the file, which says "
            "\"health\"" }));
}

TEST(RegistryCheckerTest, APageCannotAskToBePublished) {
    for (const std::string& key : { "draft", "publish_at_us", "publish_at", "status" }) {
        EXPECT_EQ(PageProblems("Body", key + ": false\n"),
                  Lines{ "content/freeze/example-page.md:7: unknown key \"" + key + "\"" });
    }
}

TEST(RegistryCheckerTest, APageNeedsABody) {
    EXPECT_EQ(PageProblems("").size(), 1u);
}

TEST(RegistryCheckerTest, LinksToTheSiteGoSomewhere) {
    const std::string rows = "{\"venues\": [" + Venue(R"("profile": {})") + ","
        + Venue("", "example-gym") + "], \"organizations\": [" + Organization("") + "], \"series\": ["
        + Series("") + "]}";
    auto problems = [&](const std::string& target) {
        return ProblemsOf(std::map<std::string, std::string>{
            { "registry/a.json", rows },
            { "content/freeze/example-page.md", PageText("[x](" + target + ")") } });
    };
    for (const char* good : {
             "/", "/events", "/events?scene=bear", "/events/calendar", "/events/series", "/events/submit",
             "/guide", "/guide/venues", "/guide/orgs", "/guide/services", "/guide/neighborhoods",
             "/guide/graveyard", "/guide/onramp", "/tips", "/guide/venues/example-tavern",
             "/guide/orgs/example-league#links", "/guide/pages/example-page",
             "/events/series/example-night", "/guide/scenes/bear", "/guide/neighborhoods/ballard",
             "/guide/sections/health", "https://example.org/guide/nowhere", "#further-down" }) {
        EXPECT_EQ(problems(good), Lines{}) << good;
    }
    for (const char* bad : {
             "/guide/venues/example-gym", "/guide/venues/nowhere", "/guide/venues/", "/guide/orgs/nowhere",
             "/guide/places/nowhere", "/guide/pages/nowhere", "/events/series/nowhere",
             "/guide/scenes/nowhere", "/guide/neighborhoods/nowhere", "/guide/sections/nowhere",
             "/admin", "/guide/venue/example-tavern", "//example.org", "/events/12" }) {
        EXPECT_EQ(problems(bad).size(), 1u) << bad;
    }
}

TEST(RegistryCheckerTest, AListingsWordsArePlainText) {
    const std::string why = " has a Markdown link, which the site would show as typed; name the page instead";
    EXPECT_EQ(RowProblems("venues", Venue(R"J("description": "[x](/tips)", )J"
                                          R"J("profile": {"crowd_vibe": "[y](/tips)", "closure_note": "[z](https://example.org)"})J")),
              (Lines{ "venues[0] example-tavern: description" + why,
                      "venues[0] example-tavern: profile.closure_note" + why,
                      "venues[0] example-tavern: profile.crowd_vibe" + why }));
}

TEST(RegistryCheckerTest, TheVocabularyCanBeCheckedAlone) {
    const RegistryFiles files = ReadRegistryFiles(RegistryTest::FixtureFolder("good"));
    EXPECT_TRUE(CheckVocabulary(files, VocabularyFromSeed()).empty());
    Vocabulary without = VocabularyFromSeed();
    without.scenes.erase("bear");
    // The venue, the place, the series, two scene links and the page.
    EXPECT_EQ(CheckVocabulary(files, without).size(), 6u);
}

TEST(RegistryCheckerTest, KnowsARealDate) {
    for (const char* good : { "2026-12-22", "2028-02-29" }) EXPECT_TRUE(IsCalendarDate(good)) << good;
    for (const char* bad : { "", "2026-2-1", "2026-13-01", "2027-02-29", "12/22/2026", "2026-12-22 " }) {
        EXPECT_FALSE(IsCalendarDate(bad)) << bad;
    }
    EXPECT_TRUE(IsCalendarDate(TodayInSeattle()));
}

}  // namespace
}  // namespace Registry
