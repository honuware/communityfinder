#include "series.h"

#include <string>

#include <gtest/gtest.h>

#include "db_schema/freshness.h"
#include "db_schema/series.h"
#include "db_schema/venues.h"
#include "events.h"
#include "photo_test_support.h"
#include "test/src/util/database_test_helper.h"
#include "util/types.h"
#include "venues.h"

namespace TableHelpers {
namespace {

KeyValueTable MakeSeries(std::string_view title, std::string_view slug) {
    return {
        { std::string(DbSchema::kSeriesTitle), std::string(title) },
        { std::string(DbSchema::kSeriesSlug), std::string(slug) },
    };
}

TEST(SeriesTest, AddAndGetByIdAndSlug) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AddAndGetByIdAndSlug", [&](Transaction& transaction) {
        Series series(testDb.GetDatabaseHelper());
        KeyValueTable values = MakeSeries("T4T", "t4t");
        values[std::string(DbSchema::kSeriesCadenceText)] = "2nd Saturdays";
        int64_t id = series.AddSeries(transaction, values);
        EXPECT_GT(id, 0);

        KeyValueTable byId = series.GetSeries(transaction, id);
        ASSERT_FALSE(byId.empty());
        EXPECT_EQ(byId.at(std::string(DbSchema::kSeriesCadenceText)), "2nd Saturdays");
        EXPECT_EQ(byId.at(std::string(DbSchema::kSeriesStatus)), DbSchema::kFreshnessStatusOpen);
        EXPECT_EQ(byId.at(std::string(DbSchema::kSeriesVolatilityTier)), "monthly");

        KeyValueTable bySlug = series.GetSeriesBySlug(transaction, "t4t");
        ASSERT_FALSE(bySlug.empty());
        EXPECT_EQ(bySlug.at(std::string(DbSchema::kSeriesId)), StringFromInt(id));
    });
}

TEST(SeriesTest, MissesAreEmpty) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("MissesAreEmpty", [&](Transaction& transaction) {
        Series series(testDb.GetDatabaseHelper());
        EXPECT_TRUE(series.GetSeries(transaction, 999999).empty());
        EXPECT_TRUE(series.GetSeriesBySlug(transaction, "no-such-series").empty());
    });
}

TEST(SeriesTest, GetSeriesByIdsReturnsTheKnownOnes) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("GetSeriesByIdsReturnsTheKnownOnes", [&](Transaction& transaction) {
        Series series(testDb.GetDatabaseHelper());
        int64_t first = series.AddSeries(transaction, MakeSeries("T4T", "t4t"));
        int64_t second = series.AddSeries(transaction, MakeSeries("Bear Happy Hour", "bhh"));
        int64_t unasked = series.AddSeries(transaction, MakeSeries("Unasked", "unasked"));

        KeyValueTableArray rows = series.GetSeriesByIds(transaction, { second, first, 999999 });
        ASSERT_EQ(rows.size(), 2u);
        // Ordered by id, whatever order they were asked for in.
        EXPECT_EQ(rows[0].at(std::string(DbSchema::kSeriesId)), StringFromInt(first));
        EXPECT_EQ(rows[1].at(std::string(DbSchema::kSeriesId)), StringFromInt(second));
        EXPECT_NE(rows[1].at(std::string(DbSchema::kSeriesId)), StringFromInt(unasked));

        EXPECT_TRUE(series.GetSeriesByIds(transaction, {}).empty());
    });
}

TEST(SeriesTest, GetActiveSeriesDropsClosedAndMovedAndSortsByTitle) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction(
        "GetActiveSeriesDropsClosedAndMovedAndSortsByTitle", [&](Transaction& transaction) {
        Series series(testDb.GetDatabaseHelper());
        auto addWithStatus = [&](std::string_view title, std::string_view slug,
                                 std::string_view status) {
            KeyValueTable values = MakeSeries(title, slug);
            values[std::string(DbSchema::kSeriesStatus)] = std::string(status);
            return series.AddSeries(transaction, values);
        };
        int64_t unverified = addWithStatus(
            "Underwear Night", "underwear-night", DbSchema::kFreshnessStatusUnverified);
        int64_t open = addWithStatus("Bear Happy Hour", "bear-happy-hour",
                                     DbSchema::kFreshnessStatusOpen);
        int64_t seasonal = addWithStatus("Pride Picnic", "pride-picnic",
                                         DbSchema::kFreshnessStatusSeasonal);
        addWithStatus("Closed Night", "closed-night", DbSchema::kFreshnessStatusClosed);
        addWithStatus("Moved Night", "moved-night", DbSchema::kFreshnessStatusMoved);

        KeyValueTableArray rows = series.GetActiveSeries(transaction);
        ASSERT_EQ(rows.size(), 3u);
        EXPECT_EQ(rows[0].at(std::string(DbSchema::kSeriesId)), StringFromInt(open));
        EXPECT_EQ(rows[1].at(std::string(DbSchema::kSeriesId)), StringFromInt(seasonal));
        EXPECT_EQ(rows[2].at(std::string(DbSchema::kSeriesId)), StringFromInt(unverified));

        // A closed series keeps its page.
        EXPECT_FALSE(series.GetSeriesBySlug(transaction, "closed-night").empty());
    });
}

TEST(SeriesTest, UpdateBumpsUpdatedUs) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("UpdateBumpsUpdatedUs", [&](Transaction& transaction) {
        Series series(testDb.GetDatabaseHelper());
        KeyValueTable values = MakeSeries("T4T", "t4t");
        // updated_us = 0 makes the bump observable (insert and update can share a microsecond).
        values[std::string(DbSchema::kSeriesUpdatedUs)] = "0";
        int64_t id = series.AddSeries(transaction, values);

        series.UpdateSeries(transaction, id, {
            { std::string(DbSchema::kSeriesStatus), std::string(DbSchema::kFreshnessStatusClosed) },
            { std::string(DbSchema::kSeriesLastVerifiedAtUs), "1700000000000000" },
        });

        KeyValueTable row = series.GetSeries(transaction, id);
        EXPECT_EQ(row.at(std::string(DbSchema::kSeriesStatus)), DbSchema::kFreshnessStatusClosed);
        EXPECT_EQ(row.at(std::string(DbSchema::kSeriesLastVerifiedAtUs)), "1700000000000000");
        EXPECT_GT(std::stoll(row.at(std::string(DbSchema::kSeriesUpdatedUs))), 0);
    });
}

TEST(SeriesTest, DuplicateSlugThrows) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DuplicateSlugThrows", [&](Transaction& transaction) {
        Series series(testDb.GetDatabaseHelper());
        series.AddSeries(transaction, MakeSeries("T4T", "t4t"));
        // The unique violation aborts the transaction — last statement.
        EXPECT_THROW(series.AddSeries(transaction, MakeSeries("T4T again", "t4t")),
                     std::exception);
    });
}

// CM3: a series shows its own photo, else its venue's, else none.
TEST(SeriesTest, GetPhotoOwnersPicksOwnThenVenue) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("GetPhotoOwnersPicksOwnThenVenue", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        Series series(databaseHelper);
        int64_t venueId = Venues(databaseHelper).AddVenue(transaction, {
            { std::string(DbSchema::kVenuesName), "Sample Hall" } });
        PhotoTest::AttachTestPhoto(transaction, databaseHelper, DbSchema::kVenuesTable, venueId);
        auto addAtVenue = [&](std::string_view slug) {
            KeyValueTable values = MakeSeries(slug, slug);
            values[std::string(DbSchema::kSeriesVenueId)] = StringFromInt(venueId);
            return series.AddSeries(transaction, values);
        };
        int64_t own = addAtVenue("own");
        PhotoTest::AttachTestPhoto(transaction, databaseHelper, DbSchema::kSeriesTable, own);
        int64_t fromVenue = addAtVenue("from-venue");
        int64_t none = series.AddSeries(transaction, MakeSeries("None", "none"));

        KeyValueTableArray rows = series.GetPhotoOwners(transaction, { none, fromVenue, own });
        ASSERT_EQ(rows.size(), 3u);
        // Ordered by id.
        EXPECT_EQ(rows[0].at(std::string(DbSchema::kSeriesId)), StringFromInt(own));
        EXPECT_EQ(rows[0].at(std::string(kPhotoOwnerTable)), DbSchema::kSeriesTable);
        EXPECT_EQ(rows[0].at(std::string(kPhotoOwnerId)), StringFromInt(own));
        EXPECT_EQ(rows[1].at(std::string(kPhotoOwnerTable)), DbSchema::kVenuesTable);
        EXPECT_EQ(rows[1].at(std::string(kPhotoOwnerId)), StringFromInt(venueId));
        EXPECT_EQ(rows[2].at(std::string(kPhotoOwnerTable)), "");
        EXPECT_EQ(rows[2].at(std::string(kPhotoOwnerId)), "");
        EXPECT_TRUE(series.GetPhotoOwners(transaction, {}).empty());
    });
}

// series_video_url_check: '' or a canonical link only.
TEST(SeriesTest, VideoUrlTakesACanonicalLink) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("VideoUrlTakesACanonicalLink", [&](Transaction& transaction) {
        Series series(testDb.GetDatabaseHelper());
        KeyValueTable values = MakeSeries("T4T", "t4t");
        values[std::string(DbSchema::kSeriesVideoUrl)] = "https://vimeo.com/76979871";
        int64_t id = series.AddSeries(transaction, values);
        EXPECT_EQ(series.GetSeries(transaction, id).at(std::string(DbSchema::kSeriesVideoUrl)),
                  "https://vimeo.com/76979871");
    });
}

TEST(SeriesTest, NonCanonicalVideoUrlThrows) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("NonCanonicalVideoUrlThrows", [&](Transaction& transaction) {
        Series series(testDb.GetDatabaseHelper());
        KeyValueTable values = MakeSeries("T4T", "t4t");
        values[std::string(DbSchema::kSeriesVideoUrl)] = "<iframe src=\"https://vimeo.com/1\">";
        // The CHECK violation aborts the transaction — last statement.
        EXPECT_THROW(series.AddSeries(transaction, values), std::exception);
    });
}

// EV7: the index leaves 18+ series out unless they're included.
TEST(SeriesTest, GetActiveSeriesLeavesOutAdultSeriesUnlessIncluded) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("GetActiveSeriesAdult", [&](Transaction& transaction) {
        Series series(testDb.GetDatabaseHelper());
        const std::string adult(DbSchema::kSeriesAdult);
        const int64_t plain = series.AddSeries(transaction, {
            { std::string(DbSchema::kSeriesTitle), "Board Games" },
            { std::string(DbSchema::kSeriesSlug), "board-games" } });
        const int64_t rope = series.AddSeries(transaction, {
            { std::string(DbSchema::kSeriesTitle), "Rope Nights" },
            { std::string(DbSchema::kSeriesSlug), "rope-nights" }, { adult, "true" } });
        EXPECT_EQ(series.GetSeries(transaction, plain).at(adult), "f");
        // An update that doesn't mention it leaves it alone.
        series.UpdateSeries(transaction, rope, { { std::string(DbSchema::kSeriesTitle), "Rope Night" } });
        EXPECT_EQ(series.GetSeries(transaction, rope).at(adult), "t");

        auto titles = [&](const KeyValueTableArray& rows) {
            std::string joined;
            for (const KeyValueTable& row : rows) joined += row.at(std::string(DbSchema::kSeriesTitle)) + ";";
            return joined;
        };
        EXPECT_EQ(titles(series.GetActiveSeries(transaction)), "Board Games;");
        EXPECT_EQ(titles(series.GetActiveSeries(transaction, AdultVisibility::kGate)), "Board Games;");
        EXPECT_EQ(titles(series.GetActiveSeries(transaction, AdultVisibility::kInclude)),
                  "Board Games;Rope Night;");
    });
}

}  // namespace
}  // namespace TableHelpers
