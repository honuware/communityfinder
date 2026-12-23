#include "listing_claims.h"

#include <string>

#include <gtest/gtest.h>

#include "business_logic/auth/server_config.h"
#include "business_logic/feedback/feedback_result.h"
#include "endpoints/events_endpoint_test_support.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "util/types.h"

// CM1 §4.2 — the claim routes.
namespace Endpoints {
namespace {

using namespace EventsEndpointTest;

std::string ClaimBody(std::string_view type, int64_t id) {
    return R"({"target_type": ")" + std::string(type) + R"(", "target_id": )" + StringFromInt(id) +
           R"(, "relationship": "owner", "how_to_verify": "Call the bar."})";
}

std::string ErrorCodeIn(const crow::response& resp) {
    return Json::Value::FromText(resp.body)["error_code"].Get<std::string>();
}

TEST(ListingClaimsEndpointTest, EveryRouteNeedsASignedInMember) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("EveryRouteNeedsASignedInMember", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, testDb.GetDatabaseHelper());
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Post, "/api/listing_claims", ClaimBody("venue", listings.venueId)).code, 401);
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Get, "/api/listing_claims/mine").code, 401);
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Patch, "/api/listing_claims/1", R"({"relationship": "owner"})").code, 401);
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Delete, "/api/listing_claims/1").code, 401);
    });
    Auth::ServerConfig::Shutdown();
}

TEST(ListingClaimsEndpointTest, AnUnconfirmedEmailCannotClaim) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AnUnconfirmedEmailCannotClaim", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, testDb.GetDatabaseHelper());
        const int64_t personId = SignIn(transaction, testDb, helper, "member@example.com", false);
        transaction.RunSqlStatement("UPDATE people SET email_verified_at = NULL WHERE id = $1", StringFromInt(personId));

        crow::response refused = Request(helper, crow::HTTPMethod::Post, "/api/listing_claims",
                                         ClaimBody("venue", listings.venueId));
        ASSERT_EQ(refused.code, 403) << refused.body;
        EXPECT_EQ(ErrorCodeIn(refused), Feedback::kFeedbackErrorEmailNotConfirmed);
    });
    Auth::ServerConfig::Shutdown();
}

// EV7: claiming an 18+ series by its id doesn't tell the claimant what it is
// while the site isn't listing them, until a curator approves the claim.
TEST(ListingClaimsEndpointTest, AHiddenAdultSeriesIsNotNamedToAClaimant) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AHiddenAdultSeriesIsNotNamedToAClaimant", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, testDb.GetDatabaseHelper());
        transaction.RunSqlStatement("UPDATE series SET adult = TRUE WHERE id = $1", StringFromInt(listings.seriesId));
        SignIn(transaction, testDb, helper, "owner@example.com", false);
        crow::response claimed = Request(helper, crow::HTTPMethod::Post, "/api/listing_claims",
                                         ClaimBody("series", listings.seriesId));
        ASSERT_EQ(claimed.code, 200) << claimed.body;
        const std::string claimId = StringFromInt(Json::Value::FromText(claimed.body)["id"].Get<int64_t>());
        crow::response changed = Request(helper, crow::HTTPMethod::Patch, "/api/listing_claims/" + claimId,
                                         R"({"relationship": "organizer", "how_to_verify": "Ask me."})");
        ASSERT_EQ(changed.code, 200) << changed.body;
        crow::response mine = Request(helper, crow::HTTPMethod::Get, "/api/listing_claims/mine");
        ASSERT_EQ(mine.code, 200) << mine.body;
        const Json::Value list = Json::Value::FromText(mine.body);
        for (const Json::Value& claim : { Json::Value::FromText(claimed.body), Json::Value::FromText(changed.body),
                                          list["items"].GetArray().at(0) }) {
            EXPECT_EQ(claim["target_name"].Get<std::string>(), "");
            EXPECT_EQ(claim["target_path"].Get<std::string>(), "");
            EXPECT_TRUE(claim["target_withheld"].Get<bool>());
        }

        transaction.RunSqlStatement("UPDATE listing_claims SET status = 'approved' WHERE id = $1", claimId);
        mine = Request(helper, crow::HTTPMethod::Get, "/api/listing_claims/mine");
        EXPECT_NE(mine.body.find("Board Game Night"), std::string::npos) << mine.body;
        EXPECT_EQ(mine.body.find("target_withheld"), std::string::npos) << mine.body;
    });
    Auth::ServerConfig::Shutdown();
}

TEST(ListingClaimsEndpointTest, AMemberClaimsChangesAndLetsGoOfTheirOwn) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AMemberClaimsChangesAndLetsGoOfTheirOwn", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, testDb.GetDatabaseHelper());
        SignIn(transaction, testDb, helper, "owner@example.com", false);

        crow::response place = Request(helper, crow::HTTPMethod::Post, "/api/listing_claims",
                                       ClaimBody("place", listings.placeId));
        ASSERT_EQ(place.code, 400) << place.body;
        EXPECT_EQ(ErrorCodeIn(place), Feedback::kFeedbackErrorBadTarget);

        crow::response claimed = Request(helper, crow::HTTPMethod::Post, "/api/listing_claims",
                                         ClaimBody("organization", listings.organizationId));
        ASSERT_EQ(claimed.code, 200) << claimed.body;
        Json::Value claim = Json::Value::FromText(claimed.body);
        const int64_t claimId = claim["id"].Get<int64_t>();
        EXPECT_EQ(claim["status"].Get<std::string>(), "pending");
        EXPECT_EQ(claim["target_name"].Get<std::string>(), "Rain City League");
        EXPECT_EQ(claim["target_path"].Get<std::string>(), "/guide/orgs/rain-city-league");
        crow::response again = Request(helper, crow::HTTPMethod::Post, "/api/listing_claims",
                                       ClaimBody("organization", listings.organizationId));
        EXPECT_EQ(again.code, 400);
        EXPECT_EQ(ErrorCodeIn(again), Feedback::kFeedbackErrorAlreadyClaimed);

        crow::response mine = Request(helper, crow::HTTPMethod::Get, "/api/listing_claims/mine");
        ASSERT_EQ(mine.code, 200) << mine.body;
        EXPECT_EQ(IdsOf(Json::Value::FromText(mine.body)["items"].GetArray()), std::vector<int64_t>{ claimId });

        const std::string url = "/api/listing_claims/" + StringFromInt(claimId);
        crow::response changed = Request(helper, crow::HTTPMethod::Patch, url,
                                         R"({"relationship": "organizer", "how_to_verify": "Email the league."})");
        ASSERT_EQ(changed.code, 200) << changed.body;
        EXPECT_EQ(Json::Value::FromText(changed.body)["relationship"].Get<std::string>(), "organizer");

        SignIn(transaction, testDb, helper, "other@example.com", false);
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Patch, url, R"({"relationship": "owner"})").code, 404);
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Delete, url).code, 404);

        SwitchTo(transaction, testDb, helper, "owner@example.com");
        ASSERT_EQ(Request(helper, crow::HTTPMethod::Delete, url).code, 200);
        crow::response empty = Request(helper, crow::HTTPMethod::Get, "/api/listing_claims/mine");
        EXPECT_TRUE(Json::Value::FromText(empty.body)["items"].GetArray().empty());
    });
    Auth::ServerConfig::Shutdown();
}

}  // namespace
}  // namespace Endpoints
