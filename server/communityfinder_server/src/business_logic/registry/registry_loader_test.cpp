#include "business_logic/registry/registry_loader.h"

#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/app_seed_test_support.h"
#include "business_logic/populate_sample_data.h"
#include "business_logic/registry/registry_test_support.h"
#include "sql_util/table_helpers/guide_pages.h"
#include "sql_util/table_helpers/venues.h"
#include "test/src/util/database_test_helper.h"

namespace Registry {
namespace {

using RegistryTest::ReadFiles;

RegistryFiles GoodFiles() {
    return ReadRegistryFiles(RegistryTest::FixtureFolder("good"));
}

std::string One(Transaction& transaction, const std::string& sql) {
    return transaction.RunSqlStatementReturningOneValue(sql);
}

// Every row of every table a load writes, so two states can be compared.
std::map<std::string, StringTable> Everything(Transaction& transaction) {
    std::map<std::string, StringTable> tables;
    for (const char* table :
         { "venues", "venue_profiles", "organizations", "places", "service_listings", "event_sources",
           "series", "guide_pages", "guide_links", "venue_profile_scene_tag_assignments",
           "organization_scene_tag_assignments", "place_scene_tag_assignments",
           "guide_page_scene_tag_assignments", "series_category_assignments",
           "series_scene_tag_assignments" }) {
        tables[table] = transaction.RunSqlStatementReturningStringTable(
            "SELECT * FROM " + std::string(table) + " ORDER BY id");
    }
    return tables;
}

// Runs the body on a newly seeded database.
template <class Body>
void OnASeededDatabase(const std::string& name, Body body) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction(name, [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        body(transaction, testDb.GetDatabaseHelper());
    });
}

std::string Page(const std::string& matter) {
    return "---\ntitle: Example\nslug: example-page\nsection: freeze\n"
           "sources: [https://example.org/a]\n" + matter + "---\nBody.\n";
}

TEST(RegistryLoaderTest, TheGoodFixtureFillsEveryTable) {
    OnASeededDatabase("RegistryLoadsAll", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        const RegistryLoadReport report = LoadRegistry(transaction, databaseHelper, GoodFiles());
        EXPECT_EQ(report.leftOut, 1);

        for (const auto& [table, rows] : Everything(transaction)) EXPECT_FALSE(rows.empty()) << table;

        EXPECT_EQ(transaction.RunSqlStatementReturningStringTable(
                      "SELECT v.name, v.address, v.city, v.state, v.zip, v.latitude::text, "
                      "v.longitude::text, n.slug, p.crowd_vibe, p.price_band, p.adult::text "
                      "FROM venues v JOIN venue_profiles p ON p.venue_id = v.id "
                      "JOIN neighborhoods n ON n.id = v.neighborhood_id WHERE p.slug = 'example-tavern'"),
                  (StringTable{ { "Example Tavern", "100 Example St", "Seattle", "WA", "98122",
                                  "47.6145", "-122.3205", "capitol-hill", "A bear bar with a patio.",
                                  "$$", "false" } }));
        // The gym has a venue row and no guide page, and was never checked.
        EXPECT_EQ(One(transaction, "SELECT count(*) FROM venue_profiles"), "2");
        EXPECT_EQ(One(transaction, "SELECT status FROM venues WHERE name = 'Example Climbing Gym'"),
                  "unverified");
        EXPECT_EQ(One(transaction, "SELECT last_verified_at_us IS NULL FROM venues "
                                   "WHERE name = 'Example Climbing Gym'"), "t");
        EXPECT_EQ(One(transaction, "SELECT closure_note FROM venue_profiles WHERE slug = 'example-gone-bar'"),
                  "Example closed in 2024 when its lease ended.");
        // Links in the file's order, by tens.
        EXPECT_EQ(transaction.RunSqlStatementReturningStringTable(
                      "SELECT l.label, l.sort_order::text FROM guide_links l "
                      "JOIN venue_profiles p ON p.id = l.venue_profile_id ORDER BY l.sort_order"),
                  (StringTable{ { "Example Tavern on Instagram", "10" },
                                { "Example Tavern's website", "20" } }));
        EXPECT_EQ(transaction.RunSqlStatementReturningStringTable(
                      "SELECT l.label, l.sort_order::text FROM guide_links l "
                      "JOIN scene_tags s ON s.id = l.scene_tag_id WHERE s.slug = 'bear' ORDER BY l.sort_order"),
                  (StringTable{ { "Example Bears", "10" }, { "Example Bears chat", "20" } }));
        EXPECT_EQ(One(transaction, "SELECT v.name FROM event_sources e JOIN venues v ON v.id = e.venue_id"),
                  "Example Tavern");
        EXPECT_EQ(One(transaction, "SELECT enabled FROM event_sources"), "f");
        EXPECT_EQ(One(transaction, "SELECT v.name FROM series s JOIN venues v ON v.id = s.venue_id"),
                  "Example Tavern");
        // The table helpers' own defaults still apply.
        EXPECT_EQ(One(transaction, "SELECT volatility_tier FROM service_listings WHERE slug = 'example-barber'"),
                  "annual");
        EXPECT_EQ(One(transaction, "SELECT volatility_tier FROM service_listings WHERE slug = 'example-clinic'"),
                  "semiannual");
    });
}

TEST(RegistryLoaderTest, ASecondLoadAddsNothingAndChangesNothing) {
    OnASeededDatabase("RegistryTwice", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        LoadRegistry(transaction, databaseHelper, GoodFiles());
        const auto before = Everything(transaction);

        const RegistryLoadReport report = LoadRegistry(transaction, databaseHelper, GoodFiles());

        EXPECT_EQ(Everything(transaction), before);
        for (const RegistryLoadReport::Group& group : report.groups) {
            EXPECT_EQ(group.added, 0) << group.label;
            EXPECT_GT(group.alreadyThere, 0) << group.label;
            // What was just written matches its file.
            for (const auto& difference : group.different) {
                ADD_FAILURE() << difference.slug << " " << difference.keys.front();
            }
        }
        EXPECT_EQ(report.pages.alreadyThere, 1);
        EXPECT_TRUE(report.pages.different.empty());
        EXPECT_TRUE(report.drafts.empty());
    });
}

TEST(RegistryLoaderTest, AnEditMadeSinceIsKeptAndReported) {
    OnASeededDatabase("RegistryKeepsEdits", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        LoadRegistry(transaction, databaseHelper, GoodFiles());
        // The case of a name, a tag, a link and a page, each a curator's change.
        transaction.RunSqlStatement("UPDATE venues SET name = 'The Example Tavern', latitude = 47.5 "
                                    "WHERE name = 'Example Tavern'");
        transaction.RunSqlStatement("UPDATE venue_profiles SET adult = true, price_band = NULL "
                                    "WHERE slug = 'example-tavern'");
        transaction.RunSqlStatement("DELETE FROM organization_scene_tag_assignments");
        transaction.RunSqlStatement("DELETE FROM guide_links WHERE organization_id IS NOT NULL");
        transaction.RunSqlStatement("UPDATE event_sources SET name = 'EXAMPLE TAVERN CALENDAR', enabled = true");
        transaction.RunSqlStatement("UPDATE guide_pages SET body_markdown = 'Mine', draft = false, "
                                    "publish_at_us = 1");
        const auto before = Everything(transaction);

        const RegistryLoadReport report = LoadRegistry(transaction, databaseHelper, GoodFiles());

        EXPECT_EQ(Everything(transaction), before);
        std::map<std::string, std::vector<std::string>> different;
        for (const RegistryLoadReport::Group& group : report.groups) {
            EXPECT_EQ(group.added, 0) << group.label;
            for (const auto& difference : group.different) different[difference.slug] = difference.keys;
        }
        EXPECT_EQ(different, (std::map<std::string, std::vector<std::string>>{
            { "example-tavern", { "name", "latitude", "price_band" } },
            { "example-league", { "scene_tags", "links" } },
            { "example-tavern-calendar", { "name", "enabled" } } }));
        ASSERT_EQ(report.pages.different.size(), 1u);
        EXPECT_EQ(report.pages.different[0].keys, std::vector<std::string>{ "body" });
    });
}

TEST(RegistryLoaderTest, AVenueACuratorMadeGainsItsProfileAndKeepsItsFacts) {
    OnASeededDatabase("RegistryGainsProfile", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        const int64_t venueId = TableHelpers::Venues(databaseHelper).AddVenue(transaction, {
            { "name", "EXAMPLE tavern" }, { "city", "seattle" }, { "description", "Mine" } });
        const StringTable before = transaction.RunSqlStatementReturningStringTable("SELECT * FROM venues");

        const RegistryLoadReport report = LoadRegistry(transaction, databaseHelper, GoodFiles());

        EXPECT_EQ(transaction.RunSqlStatementReturningStringTable(
                      "SELECT * FROM venues WHERE id = $1", std::to_string(venueId)), before);
        EXPECT_EQ(One(transaction, "SELECT venue_id FROM venue_profiles WHERE slug = 'example-tavern'"),
                  std::to_string(venueId));
        // The rows that name the venue found it too.
        EXPECT_EQ(One(transaction, "SELECT venue_id FROM series"), std::to_string(venueId));
        EXPECT_EQ(report.groups[0].added, 2);
        EXPECT_EQ(report.groups[0].alreadyThere, 1);
        EXPECT_EQ(report.groups[0].gainedProfile, std::vector<std::string>{ "example-tavern" });
    });
}

// A venue whose guide page has another address keeps it: one venue, one profile.
TEST(RegistryLoaderTest, AVenueWithAnotherSlugIsReportedNotGivenASecondProfile) {
    OnASeededDatabase("RegistryOtherSlug", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        LoadRegistry(transaction, databaseHelper, GoodFiles());
        transaction.RunSqlStatement(
            "UPDATE venue_profiles SET slug = 'the-tavern' WHERE slug = 'example-tavern'");
        const RegistryLoadReport report = LoadRegistry(transaction, databaseHelper, GoodFiles());
        EXPECT_EQ(One(transaction, "SELECT count(*) FROM venue_profiles"), "2");
        ASSERT_EQ(report.groups[0].different.size(), 1u);
        EXPECT_EQ(report.groups[0].different[0].keys, std::vector<std::string>{ "slug" });
    });
}

// The database refuses the last thing to be written; nothing before it stays, and
// the caller's transaction still works.
TEST(RegistryLoaderTest, ABadLastRowLeavesNothingBehind) {
    OnASeededDatabase("RegistryRollsBack", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        const auto before = Everything(transaction);
        RegistryFiles files = GoodFiles();
        const RegistryFiles bad = ReadFiles({ { "content/nowhere/bad-page.md",
            "---\ntitle: Bad\nslug: bad-page\nsection: nowhere\n---\nBody.\n" } });
        files.pages.push_back(bad.pages.at(0));
        try {
            LoadRegistry(transaction, databaseHelper, files);
            FAIL() << "a page in no section was loaded";
        } catch (const RegistryLoadError& error) {
            EXPECT_EQ(std::string(error.what()).find("content/nowhere/bad-page.md bad-page: "), 0u)
                << error.what();
        }
        EXPECT_EQ(Everything(transaction), before);
    });
}

TEST(RegistryLoaderTest, VerifiedOnIsNoonInSeattleOnBothSidesOfAClockChange) {
    OnASeededDatabase("RegistryNoon", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        auto place = [](const std::string& slug, const std::string& verified) {
            return R"({"slug": ")" + slug + R"(", "name": "x", "place_kind": "landmark")" + verified + "}";
        };
        LoadRegistry(transaction, databaseHelper, ReadFiles({ { "registry/a.json",
            "{\"places\": [" + place("summer", R"(, "verified_on": "2026-10-31")") + ","
                + place("winter", R"(, "verified_on": "2026-11-01")") + "," + place("never", "") + "]}" } }));
        EXPECT_EQ(transaction.RunSqlStatementReturningStringTable(
                      "SELECT slug, to_char(to_timestamp(last_verified_at_us / 1000000) "
                      "AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI') FROM places "
                      "WHERE last_verified_at_us IS NOT NULL ORDER BY slug"),
                  (StringTable{ { "summer", "2026-10-31 19:00" }, { "winter", "2026-11-01 20:00" } }));
        EXPECT_EQ(One(transaction, "SELECT last_verified_at_us IS NULL FROM places WHERE slug = 'never'"), "t");
    });
}

TEST(RegistryLoaderTest, APageIsADraftNobodyCanRead) {
    OnASeededDatabase("RegistryDrafts", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        const RegistryLoadReport report = LoadRegistry(transaction, databaseHelper, GoodFiles());
        ASSERT_EQ(report.drafts.size(), 1u);
        EXPECT_EQ(report.drafts[0].file, "content/freeze/example-page.md");

        TableHelpers::GuidePages pages(databaseHelper);
        const KeyValueTable page = pages.GetPageBySlug(transaction, "example-page");
        EXPECT_EQ(page.at("draft"), "t");
        EXPECT_EQ(page.at("publish_at_us"), "");
        EXPECT_EQ(page.at("volatility_tier"), "annual");
        EXPECT_TRUE(page.at("body_markdown").starts_with("Pick one thing"));
        EXPECT_EQ(page.at("body_markdown").find('\r'), std::string::npos);
        EXPECT_TRUE(pages.GetPublishedPageBySlug(transaction, "example-page").empty());
    });
}

// The checker refuses these keys. Even unchecked, none reaches its column.
TEST(RegistryLoaderTest, NoKeyInAFileCanPublishAPage) {
    OnASeededDatabase("RegistryNeverPublishes", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        LoadRegistry(transaction, databaseHelper, ReadFiles({ { "content/freeze/example-page.md",
            Page("draft: false\npublish_at_us: 1\npublish_at: 2026-01-01\n") } }));
        EXPECT_EQ(One(transaction, "SELECT draft AND publish_at_us IS NULL FROM guide_pages"), "t");
    });
}

TEST(RegistryLoaderTest, SampleDataIsRefusedEvenWithItsSourceOff) {
    OnASeededDatabase("RegistrySampleData", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        PopulateSampleData(transaction, databaseHelper, 1);
        const auto before = Everything(transaction);
        EXPECT_THROW(LoadRegistry(transaction, databaseHelper, GoodFiles()), SampleDataPresent);
        EXPECT_EQ(Everything(transaction), before);
        transaction.RunSqlStatement("UPDATE event_sources SET enabled = false");
        EXPECT_THROW(LoadRegistry(transaction, databaseHelper, GoodFiles()), SampleDataPresent);
    });
}

// A scene a curator renamed: the files are good, and still don't fit.
TEST(RegistryLoaderTest, TheVocabularyIsCheckedAgainstThisDatabase) {
    OnASeededDatabase("RegistryVocabulary", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        // Switched off is still there.
        transaction.RunSqlStatement("UPDATE scene_tags SET enabled = false WHERE slug = 'jock'");
        transaction.RunSqlStatement("UPDATE scene_tags SET slug = 'bears' WHERE slug = 'bear'");
        const auto before = Everything(transaction);
        try {
            LoadRegistry(transaction, databaseHelper, GoodFiles());
            FAIL() << "a scene this database lacks was accepted";
        } catch (const RegistryLoadError& error) {
            EXPECT_EQ(error.Problems().size(), 6u) << error.what();
        }
        EXPECT_EQ(Everything(transaction), before);
    });
}

TEST(RegistryLoaderTest, TheCheckersOwnFoldersNeverReachTheDatabase) {
    OnASeededDatabase("RegistryIgnoresRules", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        const auto before = Everything(transaction);
        const RegistryLoadReport report = LoadRegistry(transaction, databaseHelper, ReadFiles({
            { "registry/a.json", "{}" },
            { "content_rules/a.json", R"({"pages": [{"slug": "x", "words": {"min": 1, "max": 2}}]})" },
            { "content_evidence/x.json", R"({"claims": []})" } }));
        EXPECT_EQ(report.pages.added, 0);
        EXPECT_EQ(Everything(transaction), before);
    });
}

TEST(RegistryLoaderTest, FeedSettingsAreReportedUntilThereAreColumnsForThem) {
    OnASeededDatabase("RegistryFeedKeys", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        EXPECT_TRUE(LoadRegistry(transaction, databaseHelper, GoodFiles()).feedSettingsLeftOut);
        EXPECT_EQ(One(transaction, "SELECT count(*) FROM event_sources"), "1");
    });
    // A database EV6 has migrated.
    OnASeededDatabase("RegistryFeedColumns", [](Transaction& transaction, DatabaseHelper databaseHelper) {
        for (const char* column : { "feed_format", "include_text", "exclude_text", "default_category_slugs",
                                    "default_scene_tag_slugs", "feed_permission_note" }) {
            transaction.RunSqlStatement("ALTER TABLE event_sources ADD COLUMN IF NOT EXISTS "
                                        + std::string(column) + " TEXT NOT NULL DEFAULT ''");
        }
        EXPECT_FALSE(LoadRegistry(transaction, databaseHelper, GoodFiles()).feedSettingsLeftOut);
        EXPECT_EQ(One(transaction, "SELECT feed_format || '/' || default_scene_tag_slugs FROM event_sources"),
                  "ics/bear");
    });
}

}  // namespace
}  // namespace Registry
