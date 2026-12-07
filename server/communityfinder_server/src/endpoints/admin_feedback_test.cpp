#include "admin_feedback.h"

#include <algorithm>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/auth/server_config.h"
#include "business_logic/feedback/feedback_result.h"
#include "business_logic/feedback/feedback_test_support.h"
#include "business_logic/feedback/listing_target.h"
#include "db_schema/guide_pages.h"
#include "db_schema/listing_claims.h"
#include "db_schema/listing_reports.h"
#include "db_schema/permissions.h"
#include "endpoints/events_endpoint_test_support.h"
#include "sql_util/table_helpers/listing_claims.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "util/mail/mail_helper_test_util.h"
#include "util/types.h"

// CM1 §4.3 — the curators' queue routes and the feedback settings.
namespace Endpoints {
namespace {

using namespace EventsEndpointTest;

int64_t AddReport(Transaction& transaction, TestDatabaseUtil& testDb, std::string_view kind,
                  std::string_view column, int64_t targetId) {
    return TableHelpers::ListingReports(testDb.GetDatabaseHelper())
        .Insert(transaction, ListingTest::MakeReport(kind, column, targetId));
}

std::vector<int64_t> ReportIds(EndpointTestHelper& helper, const std::string& query = "") {
    crow::response resp = Request(helper, crow::HTTPMethod::Get, "/api/admin/feedback/reports", "", query);
    EXPECT_EQ(resp.code, 200) << resp.body;
    std::vector<int64_t> ids = IdsOf(Json::Value::FromText(resp.body)["items"].GetArray());
    std::sort(ids.begin(), ids.end());
    return ids;
}

std::string ErrorCodeIn(const crow::response& resp) {
    return Json::Value::FromText(resp.body)["error_code"].Get<std::string>();
}

std::string FieldIn(const crow::response& resp) {
    return Json::Value::FromText(resp.body)["field"].Get<std::string>();
}

TEST(AdminFeedbackEndpointTest, OnlyQueueWorkersGetIn) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OnlyQueueWorkersGetIn", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        const std::vector<std::pair<crow::HTTPMethod, std::string>> routes = {
            { crow::HTTPMethod::Get, "/api/admin/feedback/reports" },
            { crow::HTTPMethod::Post, "/api/admin/feedback/reports" },
            { crow::HTTPMethod::Post, "/api/admin/feedback/reports/1/resolve" },
            { crow::HTTPMethod::Get, "/api/admin/feedback/claims" },
            { crow::HTTPMethod::Post, "/api/admin/feedback/claims/1/review" },
            { crow::HTTPMethod::Get, "/api/admin/feedback/summary" },
            { crow::HTTPMethod::Get, "/api/admin/feedback/email_pace" },
            { crow::HTTPMethod::Put, "/api/admin/feedback/email_pace" },
            { crow::HTTPMethod::Get, "/api/admin/feedback/settings" },
            { crow::HTTPMethod::Patch, "/api/admin/feedback/settings" },
        };
        for (const auto& [method, url] : routes) {
            EXPECT_EQ(Request(helper, method, url, "{}").code, 401) << url;
        }
        SignIn(transaction, testDb, helper, "member@example.com", false);
        for (const auto& [method, url] : routes) {
            EXPECT_EQ(Request(helper, method, url, "{}").code, 403) << url;
        }
    });
    Auth::ServerConfig::Shutdown();
}

TEST(AdminFeedbackEndpointTest, EachCuratorSeesAndDecidesOnlyTheirItems) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("EachCuratorSeesAndDecidesOnlyTheirItems", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, testDb.GetDatabaseHelper());
        const int64_t eventReport = AddReport(transaction, testDb, "closed", DbSchema::kListingReportsEventId, listings.eventId);
        const int64_t orgReport = AddReport(transaction, testDb, "new_info", DbSchema::kListingReportsOrganizationId, listings.organizationId);
        const int64_t tip = AddReport(transaction, testDb, "tip", "", 0);

        // An events curator.
        const int64_t eventsId = SignIn(transaction, testDb, helper, "events@example.com", true);
        EXPECT_EQ(ReportIds(helper), (std::vector<int64_t>{ eventReport, tip }));
        crow::response outside = Request(helper, crow::HTTPMethod::Post,
            "/api/admin/feedback/reports/" + StringFromInt(orgReport) + "/resolve", R"({"outcome": "resolved"})");
        EXPECT_EQ(outside.code, 404) << outside.body;
        crow::response resolved = Request(helper, crow::HTTPMethod::Post,
            "/api/admin/feedback/reports/" + StringFromInt(eventReport) + "/resolve",
            R"({"outcome": "resolved", "notes": "Marked cancelled.", "stamp_verified": true, "notify": true})");
        ASSERT_EQ(resolved.code, 200) << resolved.body;
        Json::Value decision = Json::Value::FromText(resolved.body);
        EXPECT_EQ(decision["status"].Get<std::string>(), "resolved");
        EXPECT_FALSE(decision["emailed"].Get<bool>());  // no address to reach them
        crow::response twice = Request(helper, crow::HTTPMethod::Post,
            "/api/admin/feedback/reports/" + StringFromInt(eventReport) + "/resolve", R"({"outcome": "dismissed"})");
        EXPECT_EQ(twice.code, 400);
        EXPECT_EQ(ErrorCodeIn(twice), Feedback::kFeedbackErrorNotEditable);
        EXPECT_EQ(ReportIds(helper, "status=new"), (std::vector<int64_t>{ tip }));
        EXPECT_EQ(ReportIds(helper, "status=resolved"), (std::vector<int64_t>{ eventReport }));

        // The curator's view carries the notes.
        crow::response list = Request(helper, crow::HTTPMethod::Get, "/api/admin/feedback/reports", "", "status=resolved");
        const Json::Value listed = Json::Value::FromText(list.body);
        const Json::Value* row = FindById(listed["items"].GetArray(), eventReport);
        ASSERT_NE(row, nullptr);
        EXPECT_EQ((*row)["review_notes"].Get<std::string>(), "Marked cancelled.");
        // No address and no account: nothing to offer "let them know" for.
        EXPECT_FALSE((*row)["can_notify"].Get<bool>());

        // A guide curator.
        const int64_t guideId = SignIn(transaction, testDb, helper, "guide@example.com", false);
        helper.GrantPermissionToPerson(transaction, guideId, DbSchema::kPermissionManageGuide);
        EXPECT_EQ(ReportIds(helper), (std::vector<int64_t>{ orgReport, tip }));

        // Someone holding both sees everything.
        SwitchTo(transaction, testDb, helper, "events@example.com");
        FeedbackTest::AddToRole(transaction, testDb.GetDatabaseHelper(), eventsId,
            FeedbackTest::AddRoleWith(transaction, testDb.GetDatabaseHelper(), "guide_too",
                                      DbSchema::kPermissionManageGuide));
        EXPECT_EQ(ReportIds(helper), (std::vector<int64_t>{ eventReport, orgReport, tip }));

        crow::response badStatus = Request(helper, crow::HTTPMethod::Get, "/api/admin/feedback/reports", "", "status=open");
        EXPECT_EQ(badStatus.code, 400);
        EXPECT_EQ(FieldIn(badStatus), "status");
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Get, "/api/admin/feedback/reports", "", "limit=0").code, 400);
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Get, "/api/admin/feedback/reports", "", "members_only=yes").code, 400);
        EXPECT_EQ(ReportIds(helper, "limit=1&offset=0").size(), 1u);
    });
    Auth::ServerConfig::Shutdown();
}

TEST(AdminFeedbackEndpointTest, ACuratorReviewsAClaimAndTheClaimantHears) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ACuratorReviewsAClaimAndTheClaimantHears", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, testDb.GetDatabaseHelper());
        const int64_t ownerId = SignIn(transaction, testDb, helper, "owner@example.com", false);
        const int64_t claimId = FeedbackTest::AddClaim(transaction, testDb.GetDatabaseHelper(), ownerId,
                                                       *Feedback::ParseTarget("venue", listings.venueId), "pending");
        SignIn(transaction, testDb, helper, "events@example.com", true);
        auto mail = helper.GetMailHelper();
        const size_t before = mail->GetMessages().size();

        crow::response claims = Request(helper, crow::HTTPMethod::Get, "/api/admin/feedback/claims", "", "status=pending");
        ASSERT_EQ(claims.code, 200) << claims.body;
        const Json::Value listed = Json::Value::FromText(claims.body);
        const Json::Value* claim = FindById(listed["items"].GetArray(), claimId);
        ASSERT_NE(claim, nullptr);
        EXPECT_EQ((*claim)["claimant_email"].Get<std::string>(), "owner@example.com");
        EXPECT_EQ((*claim)["target_name"].Get<std::string>(), "The Cuff");

        crow::response bad = Request(helper, crow::HTTPMethod::Post,
            "/api/admin/feedback/claims/" + StringFromInt(claimId) + "/review", R"({"decision": "bless"})");
        EXPECT_EQ(bad.code, 400);
        EXPECT_EQ(ErrorCodeIn(bad), Feedback::kFeedbackErrorBadValue);
        crow::response approved = Request(helper, crow::HTTPMethod::Post,
            "/api/admin/feedback/claims/" + StringFromInt(claimId) + "/review",
            R"({"decision": "approve", "notes": "Their email is at the bar's domain."})");
        ASSERT_EQ(approved.code, 200) << approved.body;
        Json::Value decision = Json::Value::FromText(approved.body);
        EXPECT_EQ(decision["status"].Get<std::string>(), "approved");
        EXPECT_TRUE(decision["emailed"].Get<bool>());
        ASSERT_EQ(mail->GetMessages().size(), before + 1);
        EXPECT_EQ(mail->GetMessages().back().GetTo()[0].address, "owner@example.com");
    });
    Auth::ServerConfig::Shutdown();
}

TEST(AdminFeedbackEndpointTest, TheSummaryTheHandTipAndTheCallersOwnPace) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheSummaryTheHandTipAndTheCallersOwnPace", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, testDb.GetDatabaseHelper());
        AddReport(transaction, testDb, "closed", DbSchema::kListingReportsEventId, listings.eventId);
        AddReport(transaction, testDb, "new_info", DbSchema::kListingReportsOrganizationId, listings.organizationId);
        SignIn(transaction, testDb, helper, "events@example.com", true);

        crow::response summary = Request(helper, crow::HTTPMethod::Get, "/api/admin/feedback/summary");
        ASSERT_EQ(summary.code, 200) << summary.body;
        EXPECT_EQ(Json::Value::FromText(summary.body)["new_reports"].Get<int64_t>(), 1);
        EXPECT_EQ(Json::Value::FromText(summary.body)["pending_claims"].Get<int64_t>(), 0);

        crow::response tip = Request(helper, crow::HTTPMethod::Post, "/api/admin/feedback/reports",
            R"({"source": "newsletter", "message": "A softball league starts in May."})");
        ASSERT_EQ(tip.code, 200) << tip.body;
        EXPECT_EQ(Json::Value::FromText(tip.body)["kind"].Get<std::string>(), "tip");
        EXPECT_EQ(Json::Value::FromText(tip.body)["source"].Get<std::string>(), "newsletter");
        EXPECT_FALSE(Json::Value::FromText(tip.body)["can_notify"].Get<bool>());
        crow::response withAddress = Request(helper, crow::HTTPMethod::Post, "/api/admin/feedback/reports",
            R"({"source": "email", "message": "A choir is starting up.", "reply_email": "reader@example.com"})");
        ASSERT_EQ(withAddress.code, 200) << withAddress.body;
        EXPECT_TRUE(Json::Value::FromText(withAddress.body)["can_notify"].Get<bool>());
        summary = Request(helper, crow::HTTPMethod::Get, "/api/admin/feedback/summary");
        EXPECT_EQ(Json::Value::FromText(summary.body)["new_reports"].Get<int64_t>(), 3);
        crow::response badSource = Request(helper, crow::HTTPMethod::Post, "/api/admin/feedback/reports",
            R"({"source": "site", "message": "x"})");
        EXPECT_EQ(badSource.code, 400);
        EXPECT_EQ(FieldIn(badSource), "source");

        crow::response pace = Request(helper, crow::HTTPMethod::Get, "/api/admin/feedback/email_pace");
        ASSERT_EQ(pace.code, 200) << pace.body;
        EXPECT_EQ(Json::Value::FromText(pace.body)["pace"].Get<std::string>(), "hourly");
        crow::response daily = Request(helper, crow::HTTPMethod::Put, "/api/admin/feedback/email_pace", R"({"pace": "daily"})");
        ASSERT_EQ(daily.code, 200) << daily.body;
        EXPECT_EQ(Json::Value::FromText(daily.body)["pace"].Get<std::string>(), "daily");
        crow::response weekly = Request(helper, crow::HTTPMethod::Put, "/api/admin/feedback/email_pace", R"({"pace": "weekly"})");
        EXPECT_EQ(weekly.code, 400);
        EXPECT_EQ(FieldIn(weekly), "pace");

        // Another curator's pace is their own.
        const int64_t guideId = SignIn(transaction, testDb, helper, "guide@example.com", false);
        helper.GrantPermissionToPerson(transaction, guideId, DbSchema::kPermissionManageGuide);
        pace = Request(helper, crow::HTTPMethod::Get, "/api/admin/feedback/email_pace");
        EXPECT_EQ(Json::Value::FromText(pace.body)["pace"].Get<std::string>(), "hourly");
    });
    Auth::ServerConfig::Shutdown();
}

TEST(AdminFeedbackEndpointTest, TheSettingsAreAnAdminsAndChecked) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheSettingsAreAnAdminsAndChecked", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        SignIn(transaction, testDb, helper, "events@example.com", true);
        EXPECT_EQ(Request(helper, crow::HTTPMethod::Get, "/api/admin/feedback/settings").code, 403);

        const int64_t adminId = SignIn(transaction, testDb, helper, "admin@example.com", false);
        helper.GrantPermissionToPerson(transaction, adminId, DbSchema::kPermissionAdminPortal);
        crow::response settings = Request(helper, crow::HTTPMethod::Get, "/api/admin/feedback/settings");
        ASSERT_EQ(settings.code, 200) << settings.body;
        Json::Value read = Json::Value::FromText(settings.body);
        EXPECT_EQ(read["feedback_keep_days"]["value"].Get<int64_t>(), 365);
        EXPECT_EQ(read["feedback_keep_days"]["min"].Get<int64_t>(), 30);
        EXPECT_EQ(read["feedback_keep_days"]["max"].Get<int64_t>(), 1825);
        EXPECT_TRUE(read["feedback_accept_signed_out"]["value"].Get<bool>());
        EXPECT_EQ(read["feedback_member_hourly"]["value"].Get<int64_t>(), 20);

        crow::response tooShort = Request(helper, crow::HTTPMethod::Patch, "/api/admin/feedback/settings",
                                          R"({"feedback_keep_days": 10, "feedback_accept_signed_out": false})");
        ASSERT_EQ(tooShort.code, 400) << tooShort.body;
        EXPECT_EQ(ErrorCodeIn(tooShort), "KEEP_DAYS_OUT_OF_RANGE");
        EXPECT_EQ(FieldIn(tooShort), "feedback_keep_days");
        crow::response notANumber = Request(helper, crow::HTTPMethod::Patch, "/api/admin/feedback/settings",
                                            R"({"feedback_member_hourly": "lots"})");
        EXPECT_EQ(notANumber.code, 400);
        EXPECT_EQ(FieldIn(notANumber), "feedback_member_hourly");

        crow::response saved = Request(helper, crow::HTTPMethod::Patch, "/api/admin/feedback/settings",
                                       R"({"feedback_keep_days": 90, "feedback_accept_signed_out": false})");
        ASSERT_EQ(saved.code, 200) << saved.body;
        Json::Value after = Json::Value::FromText(saved.body);
        EXPECT_EQ(after["feedback_keep_days"]["value"].Get<int64_t>(), 90);
        EXPECT_FALSE(after["feedback_accept_signed_out"]["value"].Get<bool>());
        EXPECT_EQ(after["feedback_message_max_length"]["value"].Get<int64_t>(), 2000);
    });
    Auth::ServerConfig::Shutdown();
}

}  // namespace
}  // namespace Endpoints
