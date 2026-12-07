#include "business_logic/feedback/listing_target.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "db_schema/venue_profiles.h"
#include "db_schema/venues.h"
#include "sql_util/database_access/transaction.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "sql_util/table_helpers/venue_profiles.h"
#include "sql_util/table_helpers/venues.h"
#include "test/src/util/database_test_helper.h"
#include "util/types.h"

// CM1 §3.2 — parsing a target, its domains, and the reads and the stamp on
// each listing table.
namespace Feedback {
namespace {

const std::vector<std::pair<std::string_view, ListingTargetType>> kEveryType = {
    { "venue", ListingTargetType::kVenue },
    { "organization", ListingTargetType::kOrganization },
    { "place", ListingTargetType::kPlace },
    { "service_listing", ListingTargetType::kServiceListing },
    { "guide_page", ListingTargetType::kGuidePage },
    { "series", ListingTargetType::kSeries },
    { "event", ListingTargetType::kEvent },
};

// Each type of the test listings, as a target.
std::vector<ListingTarget> TargetsOf(const ListingTest::Listings& listings) {
    return {
        { ListingTargetType::kVenue, listings.venueId },
        { ListingTargetType::kOrganization, listings.organizationId },
        { ListingTargetType::kPlace, listings.placeId },
        { ListingTargetType::kServiceListing, listings.serviceListingId },
        { ListingTargetType::kGuidePage, listings.guidePageId },
        { ListingTargetType::kSeries, listings.seriesId },
        { ListingTargetType::kEvent, listings.eventId },
    };
}

TEST(ListingTargetTest, EveryTypeParsesAndNamesItselfBothWays) {
    for (const auto& [name, type] : kEveryType) {
        EXPECT_EQ(TargetTypeName(type), name);
        ASSERT_TRUE(ParseTargetType(name).has_value()) << name;
        EXPECT_EQ(*ParseTargetType(name), type) << name;
        std::optional<ListingTarget> target = ParseTarget(name, 12);
        ASSERT_TRUE(target.has_value()) << name;
        EXPECT_EQ(target->type, type);
        EXPECT_EQ(target->id, 12);
        // The column is the type's API name plus _id.
        EXPECT_EQ(ColumnFor(type), std::string(name) + "_id");
    }
}

TEST(ListingTargetTest, AnUnknownTypeOrABadIdIsNoTarget) {
    for (std::string_view bad : { "", "Venue", "venues", "tip", "event ", "people" }) {
        EXPECT_FALSE(ParseTargetType(bad).has_value()) << "\"" << bad << "\"";
        EXPECT_FALSE(ParseTarget(bad, 1).has_value()) << "\"" << bad << "\"";
    }
    EXPECT_FALSE(ParseTarget("venue", 0).has_value());
    EXPECT_FALSE(ParseTarget("venue", -4).has_value());
}

// Pin-down 10.
TEST(ListingTargetTest, EachTypeBelongsToWhoeverCanEditIt) {
    auto domains = [](ListingTargetType type) {
        return DomainsFor(ListingTarget{ type, 1 });
    };
    for (ListingTargetType type : { ListingTargetType::kEvent, ListingTargetType::kSeries }) {
        EXPECT_TRUE(domains(type).events);
        EXPECT_FALSE(domains(type).guide);
    }
    for (ListingTargetType type :
         { ListingTargetType::kOrganization, ListingTargetType::kPlace,
           ListingTargetType::kServiceListing, ListingTargetType::kGuidePage }) {
        EXPECT_FALSE(domains(type).events);
        EXPECT_TRUE(domains(type).guide);
    }
    EXPECT_TRUE(domains(ListingTargetType::kVenue).events);
    EXPECT_TRUE(domains(ListingTargetType::kVenue).guide);
    // A tip names nothing, so it's either's.
    EXPECT_TRUE(DomainsFor(std::nullopt).events);
    EXPECT_TRUE(DomainsFor(std::nullopt).guide);
}

TEST(ListingTargetTest, TargetOfRowFindsTheOneTargetColumn) {
    KeyValueTable row = { { "id", "3" }, { "kind", "closed" }, { "venue_id", "" },
                          { "place_id", "17" }, { "event_id", "" } };
    std::optional<ListingTarget> target = TargetOfRow(row);
    ASSERT_TRUE(target.has_value());
    EXPECT_EQ(target->type, ListingTargetType::kPlace);
    EXPECT_EQ(target->id, 17);
    EXPECT_FALSE(TargetOfRow({ { "id", "4" }, { "kind", "tip" }, { "venue_id", "" } }).has_value());
}

TEST(ListingTargetTest, ExistsNamesAndPathsForEveryType) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ExistsNamesAndPathsForEveryType", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        ListingTargetHelper helper(databaseHelper);

        const std::vector<std::pair<std::string, std::string>> expected = {
            { "The Cuff", "/guide/venues/by-id/" + StringFromInt(listings.venueId) },
            { "Rain City League", "/guide/orgs/rain-city-league" },
            { "Denny Blaine", "/guide/places/denny-blaine" },
            { "Corner Barber", "/guide/services" },
            { "Bears", "/guide/pages/bears" },
            { "Board Game Night", "/events/series/board-game-night" },
            { "Board Game Night", "/events/" + StringFromInt(listings.eventId) },
        };
        const std::vector<ListingTarget> targets = TargetsOf(listings);
        for (size_t i = 0; i < targets.size(); ++i) {
            const ListingTarget& target = targets[i];
            const std::string_view type = TargetTypeName(target.type);
            EXPECT_TRUE(helper.Exists(transaction, target)) << type;
            EXPECT_EQ(helper.Name(transaction, target), expected[i].first) << type;
            EXPECT_EQ(helper.PublicPath(transaction, target), expected[i].second) << type;

            const ListingTarget missing{ target.type, target.id + 100000 };
            EXPECT_FALSE(helper.Exists(transaction, missing)) << type;
            EXPECT_EQ(helper.Name(transaction, missing), "") << type;
            EXPECT_EQ(helper.PublicPath(transaction, missing), "") << type;
        }
    });
}

TEST(ListingTargetTest, OnlyAHealthServiceListingIsHealth) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OnlyAHealthServiceListingIsHealth", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        ListingTargetHelper helper(databaseHelper);
        EXPECT_TRUE(helper.IsHealth(transaction,
            ListingTarget{ ListingTargetType::kServiceListing, listings.healthListingId }));
        EXPECT_FALSE(helper.IsHealth(transaction,
            ListingTarget{ ListingTargetType::kServiceListing, listings.serviceListingId }));
        EXPECT_FALSE(helper.IsHealth(transaction,
            ListingTarget{ ListingTargetType::kServiceListing, listings.healthListingId + 100000 }));
        // Another type with the health listing's id is not it.
        EXPECT_FALSE(helper.IsHealth(transaction,
            ListingTarget{ ListingTargetType::kVenue, listings.healthListingId }));
    });
}

// Pin-down 9: the stamp lands on the listing's own row, on each table that has
// one. An event has none.
TEST(ListingTargetTest, StampVerifiedSetsEachTablesStamp) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("StampVerifiedSetsEachTablesStamp", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        ListingTargetHelper helper(databaseHelper);
        constexpr int64_t kNowUs = 1790000000000000;

        const std::vector<std::pair<ListingTarget, std::string_view>> stamped = {
            { { ListingTargetType::kVenue, listings.venueId }, "venues" },
            { { ListingTargetType::kOrganization, listings.organizationId }, "organizations" },
            { { ListingTargetType::kPlace, listings.placeId }, "places" },
            { { ListingTargetType::kServiceListing, listings.serviceListingId }, "service_listings" },
            { { ListingTargetType::kGuidePage, listings.guidePageId }, "guide_pages" },
            { { ListingTargetType::kSeries, listings.seriesId }, "series" },
        };
        for (const auto& [target, table] : stamped) {
            EXPECT_TRUE(helper.StampVerified(transaction, target, kNowUs)) << table;
            EXPECT_EQ(transaction.RunSqlStatementReturningOneValue(
                          "SELECT last_verified_at_us::TEXT FROM " + std::string(table) +
                              " WHERE id = $1",
                          StringFromInt(target.id)),
                      StringFromInt(kNowUs))
                << table;
            EXPECT_FALSE(helper.StampVerified(
                transaction, ListingTarget{ target.type, target.id + 100000 }, kNowUs)) << table;
        }
        EXPECT_FALSE(helper.StampVerified(
            transaction, ListingTarget{ ListingTargetType::kEvent, listings.eventId }, kNowUs));
    });
}

// The venue's page shows the older of the venue's stamp and its guide
// profile's, so "mark verified" on a venue stamps both; otherwise the page's
// "Verified" month wouldn't move. Found in the 12/5 live walkthrough.
TEST(ListingTargetTest, StampVerifiedOnAVenueAlsoStampsItsGuideProfile) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("StampVerifiedOnAVenueAlsoStampsItsGuideProfile", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        constexpr int64_t kLongAgoUs = 1700000000000000;
        constexpr int64_t kNowUs = 1790000000000000;
        const int64_t profileId = TableHelpers::VenueProfiles(databaseHelper).AddProfile(transaction, {
            { std::string(DbSchema::kVenueProfilesVenueId), StringFromInt(listings.venueId) },
            { std::string(DbSchema::kVenueProfilesSlug), "the-cuff" },
            { std::string(DbSchema::kVenueProfilesLastVerifiedAtUs), StringFromInt(kLongAgoUs) },
        });
        // Another venue's profile, which the stamp leaves alone.
        const int64_t otherVenueId = TableHelpers::Venues(databaseHelper).AddVenue(transaction, {
            { std::string(DbSchema::kVenuesName), "The Other Room" },
        });
        const int64_t otherProfileId = TableHelpers::VenueProfiles(databaseHelper).AddProfile(transaction, {
            { std::string(DbSchema::kVenueProfilesVenueId), StringFromInt(otherVenueId) },
            { std::string(DbSchema::kVenueProfilesSlug), "the-other-room" },
            { std::string(DbSchema::kVenueProfilesLastVerifiedAtUs), StringFromInt(kLongAgoUs) },
        });

        ListingTargetHelper helper(databaseHelper);
        EXPECT_TRUE(helper.StampVerified(
            transaction, ListingTarget{ ListingTargetType::kVenue, listings.venueId }, kNowUs));

        auto profileStamp = [&](int64_t id) {
            return transaction.RunSqlStatementReturningOneValue(
                "SELECT last_verified_at_us::TEXT FROM venue_profiles WHERE id = $1", StringFromInt(id));
        };
        EXPECT_EQ(profileStamp(profileId), StringFromInt(kNowUs));
        EXPECT_EQ(profileStamp(otherProfileId), StringFromInt(kLongAgoUs));
        EXPECT_EQ(transaction.RunSqlStatementReturningOneValue(
                      "SELECT last_verified_at_us::TEXT FROM venues WHERE id = $1",
                      StringFromInt(listings.venueId)),
                  StringFromInt(kNowUs));
    });
}

// Pin-down 8: an event's series, for a series claimant's reports.
TEST(ListingTargetTest, SeriesOfIsAnEventsSeries) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SeriesOfIsAnEventsSeries", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        ListingTargetHelper helper(databaseHelper);

        std::optional<ListingTarget> series = helper.SeriesOf(
            transaction, ListingTarget{ ListingTargetType::kEvent, listings.eventId });
        ASSERT_TRUE(series.has_value());
        EXPECT_EQ(series->type, ListingTargetType::kSeries);
        EXPECT_EQ(series->id, listings.seriesId);

        transaction.RunSqlStatement("UPDATE events SET series_id = NULL WHERE id = $1",
                                    StringFromInt(listings.eventId));
        EXPECT_FALSE(helper.SeriesOf(
            transaction, ListingTarget{ ListingTargetType::kEvent, listings.eventId }).has_value());
        EXPECT_FALSE(helper.SeriesOf(
            transaction, ListingTarget{ ListingTargetType::kSeries, listings.seriesId }).has_value());
    });
}

}  // namespace
}  // namespace Feedback
