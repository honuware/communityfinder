#include "event_preferences.h"

#include <string>

#include <gtest/gtest.h>

#include "business_logic/app_seed_test_support.h"
#include "business_logic/auth/server_config.h"
#include "db_schema/roles.h"
#include "endpoints/events_endpoint_test_support.h"
#include "sql_util/table_helpers/adult_event_opt_ins.h"
#include "util/types.h"

// EV7 — GET / PUT /api/event_preferences, and what the choice does to what each
// person is sent.
namespace Endpoints {
namespace {

using namespace EventsEndpointTest;

constexpr const char* kUrl = "/api/event_preferences";
constexpr const char* kOn = R"({"show_adult_events": true})";
constexpr const char* kOff = R"({"show_adult_events": false})";

crow::response Get(EndpointTestHelper& helper, const std::string& url) {
    return Request(helper, crow::HTTPMethod::Get, url);
}

crow::response Put(EndpointTestHelper& helper, const std::string& body) {
    return Request(helper, crow::HTTPMethod::Put, kUrl, body);
}

// "on/available", as the GET answers.
std::string Preferences(crow::response resp) {
    EXPECT_EQ(resp.code, 200) << resp.body;
    EXPECT_EQ(resp.get_header_value("Cache-Control"), "private, no-store");
    Json::Value body = Json::Value::FromText(resp.body);
    return std::string(body["show_adult_events"].Get<bool>() ? "on" : "off") + "/"
        + (body["available"].Get<bool>() ? "available" : "unavailable");
}

template <class Body>
void WithHelper(const char* name, Body body) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction(name, [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        body(transaction, testDb, helper);
    });
    Auth::ServerConfig::Shutdown();
}

TEST(EventPreferencesTest, SignedInOnly) {
    WithHelper("SignedInOnly", [](Transaction& transaction, TestDatabaseUtil&,
                                  EndpointTestHelper& helper) {
        ListAdultEvents(transaction, helper, true);
        EXPECT_EQ(Get(helper, kUrl).code, 401);
        EXPECT_EQ(Put(helper, kOn).code, 401);
        EXPECT_EQ(transaction.RunSqlStatementReturningOneValue(
                      "SELECT count(*) FROM adult_event_opt_ins"), "0");
    });
}

TEST(EventPreferencesTest, SavesTheCallersOwnChoiceAndNobodyElses) {
    WithHelper("SavesTheCallersOwn", [](Transaction& transaction, TestDatabaseUtil& testDb,
                                        EndpointTestHelper& helper) {
        ListAdultEvents(transaction, helper, true);
        const int64_t ada = SignIn(transaction, testDb, helper, "ada@example.com", false);
        const int64_t bea = SignIn(transaction, testDb, helper, "bea@example.com", false);
        TableHelpers::AdultEventOptIns optIns(testDb.GetDatabaseHelper());
        EXPECT_EQ(Preferences(Get(helper, kUrl)), "off/available");

        // Bea names Ada in the body: it's still Bea's own setting.
        EXPECT_EQ(Preferences(Put(helper, R"({"show_adult_events": true, "person_id": )"
                                              + StringFromInt(ada) + "}")),
                  "on/available");
        EXPECT_TRUE(optIns.Has(transaction, bea));
        EXPECT_FALSE(optIns.Has(transaction, ada));

        SwitchTo(transaction, testDb, helper, "ada@example.com");
        EXPECT_EQ(Preferences(Get(helper, kUrl)), "off/available");
        EXPECT_EQ(Preferences(Put(helper, kOff)), "off/available");
        EXPECT_TRUE(optIns.Has(transaction, bea));

        SwitchTo(transaction, testDb, helper, "bea@example.com");
        EXPECT_EQ(Preferences(Put(helper, kOff)), "off/available");
        EXPECT_FALSE(optIns.Has(transaction, bea));
    });
}

TEST(EventPreferencesTest, WhileTheSiteListsNoneOnIsRefusedAndOffWorks) {
    WithHelper("WhileTheSiteListsNone", [](Transaction& transaction, TestDatabaseUtil& testDb,
                                           EndpointTestHelper& helper) {
        const int64_t ada = SignIn(transaction, testDb, helper, "ada@example.com", false);
        TableHelpers::AdultEventOptIns optIns(testDb.GetDatabaseHelper());
        crow::response refused = Put(helper, kOn);
        EXPECT_EQ(refused.code, 409);
        EXPECT_NE(refused.body.find("18+ events aren't listed here right now."),
                  std::string::npos) << refused.body;
        EXPECT_FALSE(optIns.Has(transaction, ada));

        // A choice from before the switch went off is kept, and can be undone.
        optIns.Add(transaction, ada);
        EXPECT_EQ(Preferences(Get(helper, kUrl)), "on/unavailable");
        EXPECT_EQ(Preferences(Put(helper, kOff)), "off/unavailable");
        EXPECT_FALSE(optIns.Has(transaction, ada));
    });
}

TEST(EventPreferencesTest, ABadBodyIsRefusedAndSavesNothing) {
    WithHelper("ABadBody", [](Transaction& transaction, TestDatabaseUtil& testDb,
                              EndpointTestHelper& helper) {
        ListAdultEvents(transaction, helper, true);
        const int64_t ada = SignIn(transaction, testDb, helper, "ada@example.com", false);
        for (const char* body : { "", "{}", R"({"show_adult_events": "yes"})" }) {
            EXPECT_EQ(Put(helper, body).code, 400) << body;
        }
        EXPECT_FALSE(TableHelpers::AdultEventOptIns(testDb.GetDatabaseHelper())
                         .Has(transaction, ada));
    });
}

// Not even an administrator can read who turned them on.
TEST(EventPreferencesTest, NoAdminPageOpensTheTable) {
    WithHelper("NoAdminPage", [](Transaction& transaction, TestDatabaseUtil& testDb,
                                 EndpointTestHelper& helper) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        const int64_t admin = SignInWithSeededRole(transaction, testDb, helper,
                                                   "admin@example.com", DbSchema::kRoleNameAdmin);
        TableHelpers::AdultEventOptIns(testDb.GetDatabaseHelper()).Add(transaction, admin);
        EXPECT_EQ(Get(helper, "/api/get_table_rows/events").code, 200);
        EXPECT_NE(Get(helper, "/api/get_table_rows/adult_event_opt_ins").code, 200);
        crow::response references =
            Get(helper, "/api/curation/record_references/people/" + StringFromInt(admin));
        EXPECT_EQ(references.body.find("adult_event_opt_ins"), std::string::npos)
            << references.body;
    });
}

// What one person is sent about the 18+ event: "listed" or "hidden" in the
// upcoming list (with "+note" when the list says some were hidden), then its own
// page as "open", "gated" or "404".
std::string Sees(EndpointTestHelper& helper, int64_t eventId) {
    Json::Value list =
        Json::Value::FromText(Get(helper, "/api/events/upcoming").body);
    std::string seen =
        FindById(list["items"].Get<Json::JsonArray>(), eventId) ? "listed" : "hidden";
    if (list["adult_hidden"].Get<bool>()) seen += "+note";
    crow::response page = Get(helper, "/api/events/" + StringFromInt(eventId));
    if (page.code != 200) return seen + "/" + std::to_string(page.code);
    return seen + (Json::Value::FromText(page.body)["gated"].Get<bool>() ? "/gated" : "/open");
}

TEST(AdultVisibilityTest, OnlyAMemberWhoTurnedThemOnIsSentThem) {
    WithHelper("OnlyAMember", [](Transaction& transaction, TestDatabaseUtil& testDb,
                                 EndpointTestHelper& helper) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        const World world = MakeWorld(transaction, db);
        const int64_t event = AddEvent(transaction, db, world,
            { "ropes", NowUs(transaction) + 86'400'000'000 });
        MarkAdult(transaction, db, event);
        EXPECT_EQ(Sees(helper, event), "hidden/404");
        ListAdultEvents(transaction, helper, true);
        EXPECT_EQ(Sees(helper, event), "hidden+note/gated") << "signed out";

        const int64_t ada = SignIn(transaction, testDb, helper, "ada@example.com", false);
        TableHelpers::AdultEventOptIns optIns(db);
        EXPECT_EQ(Sees(helper, event), "hidden+note/gated") << "signed in, no row";
        optIns.Add(transaction, ada);
        EXPECT_EQ(Sees(helper, event), "listed/open") << "switch on, row";

        ListAdultEvents(transaction, helper, false);
        EXPECT_EQ(Sees(helper, event), "hidden/404") << "switch off, row";
        EXPECT_TRUE(optIns.Has(transaction, ada)) << "the choice is kept";
        optIns.Remove(transaction, ada);
        EXPECT_EQ(Sees(helper, event), "hidden/404") << "switch off, no row";
        ListAdultEvents(transaction, helper, true);
        optIns.Add(transaction, ada);

        // Someone else's choice isn't theirs, and a session that ran out is
        // signed out.
        SignIn(transaction, testDb, helper, "bea@example.com", false);
        EXPECT_EQ(Sees(helper, event), "hidden+note/gated") << "another member";
        SwitchTo(transaction, testDb, helper, "ada@example.com");
        EXPECT_EQ(Sees(helper, event), "listed/open");
        transaction.RunSqlStatement("UPDATE sessions SET expires_at = 1");
        EXPECT_EQ(Sees(helper, event), "hidden+note/gated") << "expired";
    });
}

// The past list, the series pages and the subscription feed.
TEST(AdultVisibilityTest, TheOtherListsFollowTheSameChoiceAndTheFeedNever) {
    WithHelper("TheOtherLists", [](Transaction& transaction, TestDatabaseUtil& testDb,
                                   EndpointTestHelper& helper) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        const World world = MakeWorld(transaction, db);
        const int64_t past = AddEvent(transaction, db, world,
            { "ropes", NowUs(transaction) - 86'400'000'000 });
        MarkAdult(transaction, db, past);
        EventSpec soonSpec{ "t4t", NowUs(transaction) + 86'400'000'000 };
        soonSpec.title = "Series Night";
        const int64_t soon = AddEvent(transaction, db, world, soonSpec);
        MarkAdult(transaction, db, soon);
        transaction.RunSqlStatement("UPDATE series SET adult = true WHERE id = $1",
                                    StringFromInt(world.t4t));
        ListAdultEvents(transaction, helper, true);

        auto items = [&](const std::string& url, int64_t id) {
            Json::Value list = Json::Value::FromText(Get(helper, url).body);
            return FindById(list["items"].Get<Json::JsonArray>(), id) != nullptr;
        };
        const int64_t ada = SignIn(transaction, testDb, helper, "ada@example.com", false);
        EXPECT_FALSE(items("/api/events/past", past));
        EXPECT_FALSE(items("/api/event_series", world.t4t));
        TableHelpers::AdultEventOptIns(db).Add(transaction, ada);
        EXPECT_TRUE(items("/api/events/past", past));
        EXPECT_TRUE(items("/api/event_series", world.t4t));
        EXPECT_FALSE(Json::Value::FromText(
            Get(helper, "/api/event_series/t4t").body)["gated"].Get<bool>());
        EXPECT_EQ(Get(helper, "/api/events/feed.ics").body.find("Series Night"),
                  std::string::npos);
    });
}

}  // namespace
}  // namespace Endpoints
