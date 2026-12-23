#include "listing_reports.h"

#include <string>

#include <gtest/gtest.h>

#include "business_logic/auth/server_config.h"
#include "business_logic/feedback/feedback_result.h"
#include "business_logic/feedback/feedback_settings.h"
#include "business_logic/feedback/visitor_rate_limiter.h"
#include "db_schema/listing_reports.h"
#include "endpoints/events_endpoint_test_support.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "util/secrets/secrets_helper_test_util.h"
#include "util/types.h"

// CM1 §4.1 — the report and tip routes.
namespace Endpoints {
namespace {

using namespace EventsEndpointTest;

std::string Body(int64_t venueId, const std::string& extra = "") {
    return R"({"kind": "closed", "target_type": "venue", "target_id": )" + StringFromInt(venueId) +
           R"(, "page_path": "/guide/venues/by-id/)" + StringFromInt(venueId) +
           R"(", "page_title": "The Cuff", "message": "It closed last month.")" + extra + "}";
}

std::string ErrorCodeIn(const crow::response& resp) {
    return Json::Value::FromText(resp.body)["error_code"].Get<std::string>();
}

std::string FieldIn(const crow::response& resp) {
    return Json::Value::FromText(resp.body)["field"].Get<std::string>();
}

int64_t CountReports(Transaction& transaction) {
    return std::stoll(transaction.RunSqlStatementReturningOneValue("SELECT COUNT(*) FROM listing_reports"));
}

void ClearLimiters() {
    Feedback::SharedSignedOutReportLimiter().Clear();
    Feedback::SharedMemberReportLimiter().Clear();
}

TEST(ListingReportsEndpointTest, ThePublicRouteSendsAsNoOneEvenWhenSignedIn) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    ClearLimiters();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ThePublicRouteSendsAsNoOne", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, testDb.GetDatabaseHelper());

        crow::response resp = Request(helper, crow::HTTPMethod::Post, "/api/listing_reports", Body(listings.venueId));
        ASSERT_EQ(resp.code, 200) << resp.body;
        EXPECT_TRUE(Json::Value::FromText(resp.body)["sent"].Get<bool>());
        EXPECT_FALSE(Json::Value::FromText(resp.body)["kept_with_account"].Get<bool>());

        SignIn(transaction, testDb, helper, "member@example.com", false);
        ASSERT_EQ(Request(helper, crow::HTTPMethod::Post, "/api/listing_reports", Body(listings.venueId)).code, 200);
        EXPECT_EQ(CountReports(transaction), 2);
        EXPECT_EQ(transaction.RunSqlStatementReturningOneValue(
                      "SELECT COUNT(*) FROM listing_reports WHERE person_id IS NULL AND NOT from_member"), "2");
        // Nothing under their contributions.
        crow::response mine = Request(helper, crow::HTTPMethod::Get, "/api/listing_reports/mine");
        ASSERT_EQ(mine.code, 200) << mine.body;
        EXPECT_TRUE(Json::Value::FromText(mine.body)["items"].GetArray().empty());
    });
    ClearLimiters();
    Auth::ServerConfig::Shutdown();
}

// EV7: reporting an 18+ event by its id doesn't tell the sender what it is
// while the site isn't listing them.
TEST(ListingReportsEndpointTest, AHiddenAdultEventIsNotNamedToTheSender) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    ClearLimiters();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AHiddenAdultEventIsNotNamedToTheSender", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, testDb.GetDatabaseHelper());
        transaction.RunSqlStatement("UPDATE events SET adult = TRUE WHERE id = $1", StringFromInt(listings.eventId));
        SignIn(transaction, testDb, helper, "member@example.com", false);
        crow::response sent = Request(helper, crow::HTTPMethod::Post, "/api/listing_reports/mine",
            R"({"kind": "out_of_date", "target_type": "event", "target_id": )" + StringFromInt(listings.eventId) +
            R"(, "page_path": "/events", "page_title": "Events", "message": "What is this?"})");
        ASSERT_EQ(sent.code, 200) << sent.body;

        crow::response mine = Request(helper, crow::HTTPMethod::Get, "/api/listing_reports/mine");
        ASSERT_EQ(mine.code, 200) << mine.body;
        EXPECT_EQ(mine.body.find("Board Game Night"), std::string::npos) << mine.body;
        const Json::Value list = Json::Value::FromText(mine.body);
        const Json::Value& report = list["items"].GetArray().at(0);
        EXPECT_EQ(report["target_name"].Get<std::string>(), "");
        EXPECT_EQ(report["target_path"].Get<std::string>(), "");

        const std::string url = "/api/listing_reports/" + StringFromInt(report["id"].Get<int64_t>());
        const std::string edit = R"({"kind": "out_of_date", "message": "Still asking."})";
        crow::response changed = Request(helper, crow::HTTPMethod::Patch, url, edit);
        ASSERT_EQ(changed.code, 200) << changed.body;
        EXPECT_EQ(Json::Value::FromText(changed.body)["target_name"].Get<std::string>(), "");

        // Listed, it's named like any other.
        ListAdultEvents(transaction, helper, true);
        changed = Request(helper, crow::HTTPMethod::Patch, url, edit);
        EXPECT_EQ(Json::Value::FromText(changed.body)["target_name"].Get<std::string>(), "Board Game Night");
    });
    ClearLimiters();
    Auth::ServerConfig::Shutdown();
}

TEST(ListingReportsEndpointTest, AMemberSendsChangesAndWithdrawsTheirOwn) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    ClearLimiters();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AMemberSendsChangesAndWithdrawsTheirOwn", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, testDb.GetDatabaseHelper());

        EXPECT_EQ(Request(helper, crow::HTTPMethod::Post, "/api/listing_reports/mine", Body(listings.venueId)).code, 401);
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Get, "/api/listing_reports/mine").code, 401);

        SignIn(transaction, testDb, helper, "member@example.com", false);
        crow::response sent = Request(helper, crow::HTTPMethod::Post, "/api/listing_reports/mine", Body(listings.venueId));
        ASSERT_EQ(sent.code, 200) << sent.body;
        EXPECT_TRUE(Json::Value::FromText(sent.body)["kept_with_account"].Get<bool>());
        crow::response mine = Request(helper, crow::HTTPMethod::Get, "/api/listing_reports/mine");
        ASSERT_EQ(mine.code, 200) << mine.body;
        Json::Value list = Json::Value::FromText(mine.body);
        ASSERT_EQ(list["items"].GetArray().size(), 1u);
        const Json::Value& report = list["items"].GetArray()[0];
        const int64_t reportId = report["id"].Get<int64_t>();
        EXPECT_EQ(report["kind"].Get<std::string>(), "closed");
        EXPECT_EQ(report["target_type"].Get<std::string>(), "venue");
        EXPECT_EQ(report["target_name"].Get<std::string>(), "The Cuff");
        EXPECT_EQ(report["status"].Get<std::string>(), "new");
        EXPECT_TRUE(report["from_member"].Get<bool>());
        const Json::Value* notes = nullptr;
        EXPECT_FALSE(report.HasChild("review_notes", &notes));

        const std::string url = "/api/listing_reports/" + StringFromInt(reportId);
        crow::response changed = Request(helper, crow::HTTPMethod::Patch, url,
            R"({"kind": "moved", "message": "Pike Street now.", "effective_date_us": 1790000000000000})");
        ASSERT_EQ(changed.code, 200) << changed.body;
        Json::Value updated = Json::Value::FromText(changed.body);
        EXPECT_EQ(updated["kind"].Get<std::string>(), "moved");
        EXPECT_EQ(updated["message"].Get<std::string>(), "Pike Street now.");
        EXPECT_EQ(updated["effective_date_us"].Get<int64_t>(), 1790000000000000);
        crow::response badKind = Request(helper, crow::HTTPMethod::Patch, url, R"({"kind": "tip", "message": "x"})");
        EXPECT_EQ(badKind.code, 400);
        EXPECT_EQ(ErrorCodeIn(badKind), Feedback::kFeedbackErrorBadKind);

        // Someone else's isn't there for them.
        SignIn(transaction, testDb, helper, "other@example.com", false);
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Patch, url, R"({"message": "Mine now."})").code, 404);
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Delete, url).code, 404);

        SwitchTo(transaction, testDb, helper, "member@example.com");
        crow::response deleted = Request(helper, crow::HTTPMethod::Delete, url);
        ASSERT_EQ(deleted.code, 200) << deleted.body;
        EXPECT_TRUE(Json::Value::FromText(deleted.body)["deleted"].Get<bool>());
        EXPECT_EQ(CountReports(transaction), 0);
    });
    ClearLimiters();
    Auth::ServerConfig::Shutdown();
}

TEST(ListingReportsEndpointTest, ThePolicyFollowsTheSignedOutSwitch) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    ClearLimiters();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ThePolicyFollowsTheSignedOutSwitch", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, testDb.GetDatabaseHelper());

        crow::response policy = Request(helper, crow::HTTPMethod::Get, "/api/listing_reports/policy");
        ASSERT_EQ(policy.code, 200) << policy.body;
        EXPECT_TRUE(Json::Value::FromText(policy.body)["accepts_signed_out"].Get<bool>());
        EXPECT_EQ(Json::Value::FromText(policy.body)["message_max_length"].Get<int64_t>(), 2000);

        Feedback::FeedbackSettingsUpdate update;
        update.acceptSignedOut = false;
        ASSERT_TRUE(Feedback::SaveFeedbackSettings(*helper.GetSecretsHelper(), transaction, update).ok);
        policy = Request(helper, crow::HTTPMethod::Get, "/api/listing_reports/policy");
        EXPECT_FALSE(Json::Value::FromText(policy.body)["accepts_signed_out"].Get<bool>());

        crow::response refused = Request(helper, crow::HTTPMethod::Post, "/api/listing_reports", Body(listings.venueId));
        ASSERT_EQ(refused.code, 401) << refused.body;
        EXPECT_EQ(ErrorCodeIn(refused), Feedback::kFeedbackErrorSignInRequired);
        SignIn(transaction, testDb, helper, "member@example.com", false);
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Post, "/api/listing_reports/mine", Body(listings.venueId)).code, 200);
    });
    ClearLimiters();
    Auth::ServerConfig::Shutdown();
}

// Only the signed-out route is let through the CSRF guard without a token.
// (handle_full skips the app's middleware, so this asks the guard directly.)
TEST(ListingReportsEndpointTest, OnlyThePublicRouteGetsPastTheCsrfGuard) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OnlyThePublicRouteGetsPastTheCsrfGuard", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        CsrfGuard& guard = helper.GetWebApp().GetApp().get_middleware<CsrfGuard>();
        guard.SetEnabled(true);
        const auto refused = [&](crow::HTTPMethod method, const std::string& url) {
            crow::request req;
            req.method = method;
            req.url = url;
            crow::response resp;
            CsrfGuard::context context;
            guard.before_handle(req, resp, context);
            return resp.is_completed();
        };
        EXPECT_FALSE(refused(crow::HTTPMethod::Post, "/api/listing_reports"));
        EXPECT_TRUE(refused(crow::HTTPMethod::Post, "/api/listing_reports/mine"));
        EXPECT_TRUE(refused(crow::HTTPMethod::Patch, "/api/listing_reports/1"));
        EXPECT_TRUE(refused(crow::HTTPMethod::Delete, "/api/listing_reports/1"));
        EXPECT_TRUE(refused(crow::HTTPMethod::Post, "/api/listing_claims"));
        EXPECT_TRUE(refused(crow::HTTPMethod::Post, "/api/admin/feedback/reports"));
        guard.SetEnabled(false);
    });
    Auth::ServerConfig::Shutdown();
}

TEST(ListingReportsEndpointTest, TheSpamTrapTheLimitAndTheChecks) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    ClearLimiters();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheSpamTrapTheLimitAndTheChecks", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, testDb.GetDatabaseHelper());
        Feedback::FeedbackSettingsUpdate update;
        update.signedOutVisitorHourly = 1;
        ASSERT_TRUE(Feedback::SaveFeedbackSettings(*helper.GetSecretsHelper(), transaction, update).ok);

        crow::response trapped = Request(helper, crow::HTTPMethod::Post, "/api/listing_reports",
                                         Body(listings.venueId, R"(, "website": "http://spam.example")"));
        ASSERT_EQ(trapped.code, 200) << trapped.body;
        EXPECT_TRUE(Json::Value::FromText(trapped.body)["sent"].Get<bool>());
        EXPECT_EQ(CountReports(transaction), 0);

        crow::response offSite = Request(helper, crow::HTTPMethod::Post, "/api/listing_reports",
            R"({"kind": "tip", "page_path": "https://elsewhere.example/", "page_title": "x", "message": "y"})");
        ASSERT_EQ(offSite.code, 400) << offSite.body;
        EXPECT_EQ(ErrorCodeIn(offSite), Feedback::kFeedbackErrorBadPage);
        EXPECT_EQ(FieldIn(offSite), "page_path");
        crow::response wrongType = Request(helper, crow::HTTPMethod::Post, "/api/listing_reports",
            R"({"kind": "closed", "target_type": "venue", "target_id": "seven", "page_path": "/guide",)"
            R"( "page_title": "Guide", "message": "Gone."})");
        EXPECT_EQ(wrongType.code, 400);
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Post, "/api/listing_reports", "not json").code, 400);
        // An owner's update never comes this way.
        crow::response owner = Request(helper, crow::HTTPMethod::Post, "/api/listing_reports",
            R"({"kind": "owner_update", "target_type": "venue", "target_id": )" + StringFromInt(listings.venueId) +
            R"(, "page_path": "/guide", "page_title": "Guide", "message": "New hours."})");
        ASSERT_EQ(owner.code, 401) << owner.body;
        EXPECT_EQ(ErrorCodeIn(owner), Feedback::kFeedbackErrorSignInRequired);

        // None of those counted; the first real one does.
        ASSERT_EQ(Request(helper, crow::HTTPMethod::Post, "/api/listing_reports", Body(listings.venueId)).code, 200);
        crow::response limited = Request(helper, crow::HTTPMethod::Post, "/api/listing_reports", Body(listings.venueId));
        ASSERT_EQ(limited.code, 429) << limited.body;
        EXPECT_EQ(ErrorCodeIn(limited), Feedback::kFeedbackErrorRateLimited);
        EXPECT_EQ(CountReports(transaction), 1);
    });
    ClearLimiters();
    Auth::ServerConfig::Shutdown();
}

}  // namespace
}  // namespace Endpoints
