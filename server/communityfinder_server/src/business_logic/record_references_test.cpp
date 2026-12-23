#include "business_logic/record_references.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "db_schema/event_sources.h"
#include "db_schema/events.h"
#include "db_schema/adult_event_opt_ins.h"
#include "db_schema/people.h"
#include "db_schema/series.h"
#include "db_schema/venue_profiles.h"
#include "db_schema/venues.h"
#include "sql_util/table_helpers/event_sources.h"
#include "sql_util/table_helpers/adult_event_opt_ins.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "sql_util/table_helpers/series.h"
#include "sql_util/table_helpers/venue_profiles.h"
#include "sql_util/table_helpers/venues.h"
#include "test/src/util/database_test_helper.h"
#include "util/types.h"

namespace {

using Curation::CountReferences;
using Curation::ReferenceCount;

int64_t AddVenue(Transaction& transaction, TestDatabaseUtil& testDb, std::string_view name) {
    return TableHelpers::Venues(testDb.GetDatabaseHelper())
        .AddVenue(transaction, { { std::string(DbSchema::kVenuesName), std::string(name) } });
}

// The count for one referencing column, or -1 when it isn't listed.
int64_t CountOf(const std::vector<ReferenceCount>& counts, std::string_view table,
                std::string_view column) {
    for (const ReferenceCount& count : counts) {
        if (count.table == table && count.column == column) return count.count;
    }
    return -1;
}

// One entry per foreign key that points at venues, straight from the schema,
// so a table added later is counted without a change here.
TEST(RecordReferencesTest, ListsEveryForeignKeyThatPointsAtTheTable) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ReferencesListed", [&](Transaction& transaction) {
        const int64_t venue = AddVenue(transaction, testDb, "Example Bar");
        const std::vector<ReferenceCount> counts =
            CountReferences(transaction, testDb.GetDatabaseInfo(), DbSchema::kVenuesTable, venue);

        const DbSchema::TableColumnPairList children =
            testDb.GetDatabaseInfo().GetForeignKeyManager().GetChildReferences(DbSchema::kVenuesTable);
        ASSERT_EQ(counts.size(), children.size());
        for (size_t i = 0; i < children.size(); ++i) {
            EXPECT_EQ(counts[i].table, children[i].tableName);
            EXPECT_EQ(counts[i].column, children[i].columnName);
            EXPECT_EQ(counts[i].count, 0) << counts[i].table;
        }
        // The ones the venue editor names.
        for (std::string_view table : { DbSchema::kEventsTable, DbSchema::kSeriesTable,
                                        DbSchema::kEventSourcesTable,
                                        DbSchema::kVenueProfilesTable }) {
            EXPECT_EQ(CountOf(counts, table, "venue_id"), 0) << table;
        }
    });
}

TEST(RecordReferencesTest, CountsOnlyTheRowsPointingAtTheRecord) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ReferencesCounted", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t used = AddVenue(transaction, testDb, "The Cuff");
        const int64_t unused = AddVenue(transaction, testDb, "Sunset Tavern");
        TableHelpers::VenueProfiles(databaseHelper).AddProfile(transaction, {
            { std::string(DbSchema::kVenueProfilesVenueId), StringFromInt(used) },
            { std::string(DbSchema::kVenueProfilesSlug), "the-cuff" },
        });
        TableHelpers::Series series(databaseHelper);
        for (const char* slug : { "t4t", "bear-night" }) {
            series.AddSeries(transaction, {
                { std::string(DbSchema::kSeriesTitle), slug },
                { std::string(DbSchema::kSeriesSlug), slug },
                { std::string(DbSchema::kSeriesVenueId), StringFromInt(used) },
            });
        }
        TableHelpers::EventSources(databaseHelper).AddSource(transaction, {
            { std::string(DbSchema::kEventSourcesName), "The Cuff calendar" },
            { std::string(DbSchema::kEventSourcesKind),
              std::string(DbSchema::kEventSourcesKindIcsFeed) },
            { std::string(DbSchema::kEventSourcesVenueId), StringFromInt(unused) },
        });

        const std::vector<ReferenceCount> forUsed =
            CountReferences(transaction, testDb.GetDatabaseInfo(), DbSchema::kVenuesTable, used);
        EXPECT_EQ(CountOf(forUsed, DbSchema::kVenueProfilesTable, "venue_id"), 1);
        EXPECT_EQ(CountOf(forUsed, DbSchema::kSeriesTable, "venue_id"), 2);
        EXPECT_EQ(CountOf(forUsed, DbSchema::kEventSourcesTable, "venue_id"), 0);
        EXPECT_EQ(CountOf(forUsed, DbSchema::kEventsTable, "venue_id"), 0);

        const std::vector<ReferenceCount> forUnused =
            CountReferences(transaction, testDb.GetDatabaseInfo(), DbSchema::kVenuesTable, unused);
        EXPECT_EQ(CountOf(forUnused, DbSchema::kEventSourcesTable, "venue_id"), 1);
        EXPECT_EQ(CountOf(forUnused, DbSchema::kVenueProfilesTable, "venue_id"), 0);
        EXPECT_EQ(CountOf(forUnused, DbSchema::kSeriesTable, "venue_id"), 0);
    });
}

// A table name the schema doesn't have is never written into a statement.
TEST(RecordReferencesTest, RefusesATableTheSchemaDoesNotHave) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ReferencesUnknownTable", [&](Transaction& transaction) {
        EXPECT_THROW(
            CountReferences(transaction, testDb.GetDatabaseInfo(), "venues; DROP TABLE venues", 1),
            std::invalid_argument);
    });
}

// EV7: the curators' delete check says nothing about who turned on 18+ events.
TEST(RecordReferencesTest, AnAdultEventOptInIsNeverCounted) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OptInNotCounted", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t person =
            ListingTest::AddPerson(transaction, databaseHelper, "ada@example.com");
        TableHelpers::AdultEventOptIns(databaseHelper).Add(transaction, person);
        const std::vector<ReferenceCount> counts =
            CountReferences(transaction, testDb.GetDatabaseInfo(), DbSchema::kPeopleTable, person);
        EXPECT_FALSE(counts.empty());
        EXPECT_EQ(CountOf(counts, DbSchema::kAdultEventOptInsTable, "person_id"), -1);
    });
}

}  // namespace
