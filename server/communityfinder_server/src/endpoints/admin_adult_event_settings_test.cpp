#include "admin_adult_event_settings.h"

#include <string>

#include <gtest/gtest.h>

#include "business_logic/app_seed_test_support.h"
#include "business_logic/auth/server_config.h"
#include "db_schema/events.h"
#include "db_schema/roles.h"
#include "endpoints/events_endpoint_test_support.h"

// EV7 — GET / PUT /api/admin/adult_event_settings: the site's 18+ switch,
// administrators only.
namespace Endpoints {
namespace {

using namespace EventsEndpointTest;

constexpr const char* kSettingsUrl = "/api/admin/adult_event_settings";
constexpr const char* kTurnOn = R"({"adult_events_listed": true})";

crow::response GetSettings(EndpointTestHelper& helper) {
    return Request(helper, crow::HTTPMethod::Get, kSettingsUrl);
}

crow::response PutSettings(EndpointTestHelper& helper, const std::string& body) {
    return Request(helper, crow::HTTPMethod::Put, kSettingsUrl, body);
}

bool Listed(const crow::response& resp) {
    EXPECT_EQ(resp.code, 200) << resp.body;
    return Json::Value::FromText(resp.body)["adult_events_listed"].Get<bool>();
}

TEST(AdminAdultEventSettingsTest, AdministratorsOnly) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AdministratorsOnly", [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        EndpointTestHelper helper(transaction, testDb);
        EXPECT_EQ(GetSettings(helper).code, 401);
        EXPECT_EQ(PutSettings(helper, kTurnOn).code, 401);
        SignInWithSeededRole(transaction, testDb, helper, "curator@example.com",
                             DbSchema::kRoleNameCurator);
        EXPECT_EQ(GetSettings(helper).code, 403);
        EXPECT_EQ(PutSettings(helper, kTurnOn).code, 403);

        SignInWithSeededRole(transaction, testDb, helper, "admin@example.com",
                             DbSchema::kRoleNameAdmin);
        EXPECT_FALSE(Listed(GetSettings(helper))) << "nothing a curator sent was saved";
        EXPECT_TRUE(Listed(PutSettings(helper, kTurnOn)));
        EXPECT_TRUE(Listed(GetSettings(helper)));
        EXPECT_FALSE(Listed(PutSettings(helper, R"({"adult_events_listed": false})")));
    });
    Auth::ServerConfig::Shutdown();
}

TEST(AdminAdultEventSettingsTest, ABadBodyIsRefusedAndSavesNothing) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ABadBodyIsRefused", [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        EndpointTestHelper helper(transaction, testDb);
        SignInWithSeededRole(transaction, testDb, helper, "admin@example.com",
                             DbSchema::kRoleNameAdmin);
        for (const char* body : { "not json", "{}", R"({"adult_events_listed": "true"})",
                                  R"({"adult_events_listed": null})" }) {
            EXPECT_EQ(PutSettings(helper, body).code, 400) << body;
        }
        EXPECT_FALSE(Listed(GetSettings(helper)));
    });
    Auth::ServerConfig::Shutdown();
}

}  // namespace
}  // namespace Endpoints
