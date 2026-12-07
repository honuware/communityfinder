#include "get_record_references.h"

#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "business_logic/app_seed_test_support.h"
#include "business_logic/auth/server_config.h"
#include "db_schema/events.h"
#include "db_schema/guide_pages.h"
#include "db_schema/roles.h"
#include "db_schema/series.h"
#include "db_schema/venue_profiles.h"
#include "db_schema/venues.h"
#include "endpoints/events_endpoint_test_support.h"
#include "sql_util/table_helpers/series.h"
#include "sql_util/table_helpers/venue_profiles.h"
#include "sql_util/table_helpers/venues.h"
#include "util/types.h"

// AD1 review — GET /api/curation/record_references/<table>/<id>: what still
// points at a record, counted with the server's reach for the editors' delete
// check.
namespace Endpoints {
namespace {

using namespace EventsEndpointTest;
using AppSeedTest::SeedAsRecreateDatabaseDoes;

crow::response References(EndpointTestHelper& helper, std::string_view table, int64_t id) {
    return Request(helper, crow::HTTPMethod::Get,
                   "/api/curation/record_references/" + std::string(table) + "/" +
                       StringFromInt(id));
}

// The count the response gives one referencing column, or -1 when it isn't
// listed.
int64_t CountOf(const crow::response& resp, std::string_view table, std::string_view column) {
    EXPECT_EQ(resp.code, 200) << resp.body;
    if (resp.code != 200) return -1;
    // Parsed into a local first: a range-for over the temporary's array would
    // hold a reference into it after it's gone.
    const Json::Value body = Json::Value::FromText(resp.body);
    for (const Json::Value& reference : body["references"].GetArray()) {
        if (reference["table"].Get<std::string>() == table &&
            reference["column"].Get<std::string>() == column) {
            return reference["count"].Get<int64_t>();
        }
    }
    return -1;
}

// A venue with a guide profile (the guide curator's table) and a series (the
// events curator's), so each curator's count reaches a table they can't read.
struct SharedVenue {
    int64_t venue = 0;
    int64_t series = 0;
};
SharedVenue MakeSharedVenue(Transaction& transaction, TestDatabaseUtil& testDb) {
    DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
    SharedVenue shared;
    shared.venue = TableHelpers::Venues(databaseHelper).AddVenue(transaction, {
        { std::string(DbSchema::kVenuesName), "The Cuff" },
    });
    TableHelpers::VenueProfiles(databaseHelper).AddProfile(transaction, {
        { std::string(DbSchema::kVenueProfilesVenueId), StringFromInt(shared.venue) },
        { std::string(DbSchema::kVenueProfilesSlug), "the-cuff" },
    });
    shared.series = TableHelpers::Series(databaseHelper).AddSeries(transaction, {
        { std::string(DbSchema::kSeriesTitle), "Bear Night" },
        { std::string(DbSchema::kSeriesSlug), "bear-night" },
        { std::string(DbSchema::kSeriesVenueId), StringFromInt(shared.venue) },
    });
    return shared;
}

// Gated as a delete of the record is: 401 signed out, 403 without write access
// to the table, whatever the table is.
TEST(GetRecordReferencesTest, SignedOutIs401AndWithoutWriteAccessIs403) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("RecordReferencesGate", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        SeedAsRecreateDatabaseDoes(transaction, testDb);
        const SharedVenue shared = MakeSharedVenue(transaction, testDb);

        EXPECT_EQ(References(helper, DbSchema::kVenuesTable, shared.venue).code, 401);
        SignIn(transaction, testDb, helper, "member@example.com", false);
        EXPECT_EQ(References(helper, DbSchema::kVenuesTable, shared.venue).code, 403);
        // A guide curator edits venues but not series.
        SignInWithSeededRole(transaction, testDb, helper, "guide@example.com",
                             DbSchema::kRoleNameGuideCurator);
        EXPECT_EQ(References(helper, DbSchema::kSeriesTable, shared.series).code, 403);
        EXPECT_EQ(References(helper, DbSchema::kVenuesTable, shared.venue).code, 200);
    });
    Auth::ServerConfig::Shutdown();
}

// The reason the counts are the server's: each curator edits venues, and each
// sees what the other's tables hold against one.
TEST(GetRecordReferencesTest, EachCuratorCountsTheOthersTables) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("RecordReferencesReach", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        SeedAsRecreateDatabaseDoes(transaction, testDb);
        const SharedVenue shared = MakeSharedVenue(transaction, testDb);

        SignInWithSeededRole(transaction, testDb, helper, "events@example.com",
                             DbSchema::kRoleNameCurator);
        const crow::response events = References(helper, DbSchema::kVenuesTable, shared.venue);
        EXPECT_EQ(CountOf(events, DbSchema::kVenueProfilesTable, "venue_id"), 1);
        EXPECT_EQ(CountOf(events, DbSchema::kSeriesTable, "venue_id"), 1);
        EXPECT_EQ(CountOf(events, DbSchema::kEventsTable, "venue_id"), 0);

        SignInWithSeededRole(transaction, testDb, helper, "guide@example.com",
                             DbSchema::kRoleNameGuideCurator);
        const crow::response guide = References(helper, DbSchema::kVenuesTable, shared.venue);
        EXPECT_EQ(CountOf(guide, DbSchema::kSeriesTable, "venue_id"), 1);
        EXPECT_EQ(CountOf(guide, DbSchema::kVenueProfilesTable, "venue_id"), 1);
    });
    Auth::ServerConfig::Shutdown();
}

// An admin may write any table, so the name reaches the schema check: one the
// schema doesn't have is a bad request, never a statement.
TEST(GetRecordReferencesTest, ATableTheSchemaDoesNotHaveIs400) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("RecordReferencesUnknownTable", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        SeedAsRecreateDatabaseDoes(transaction, testDb);
        SignInWithSeededRole(transaction, testDb, helper, "admin@example.com",
                             DbSchema::kRoleNameAdmin);
        const crow::response unknown = References(helper, "no_such_table", 1);
        EXPECT_EQ(unknown.code, 400) << unknown.body;
        EXPECT_NE(unknown.body.find("There is no table no_such_table."), std::string::npos)
            << unknown.body;
    });
    Auth::ServerConfig::Shutdown();
}

}  // namespace
}  // namespace Endpoints
