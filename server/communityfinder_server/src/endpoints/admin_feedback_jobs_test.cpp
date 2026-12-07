#include "admin_feedback_jobs.h"

#include <string>

#include <gtest/gtest.h>

#include "business_logic/auth/server_config.h"
#include "business_logic/feedback/feedback_notifications.h"
#include "business_logic/feedback/feedback_test_support.h"
#include "db_schema/listing_reports.h"
#include "endpoints/events_endpoint_test_support.h"
#include "endpoints/jobs_endpoint_test_support.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "util/mail/mail_helper_test_util.h"
#include "util/secrets/secrets_helper_test_util.h"
#include "util/types.h"

// CM1 §4.4 — the feedback queue's two job routes. The rules are tested in
// feedback_notifications_test; this is the endpoint around them. (Both
// routes' 401/403 are scheduled_job_routes_test's, over every job name.)
namespace Endpoints {
namespace {

using namespace JobsEndpointTest;

TEST(AdminFeedbackJobsTest, TheNotifyJobTellsACuratorOnce) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheNotifyJobTellsACuratorOnce", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        DatabaseHelper db = testDb.GetDatabaseHelper();
        FeedbackTest::SetSiteAddress(transaction, *helper.GetSecretsHelper());
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t curatorId = EventsEndpointTest::SignIn(transaction, testDb, helper, "events@example.com", true);
        ASSERT_TRUE(Feedback::FeedbackNotifications(db)
                        .SetEmailPace(transaction, curatorId, "every_item", FeedbackTest::DbNowUs(transaction))
                        .ok);
        TableHelpers::ListingReports(db).Insert(
            transaction, ListingTest::MakeReport("closed", DbSchema::kListingReportsEventId, listings.eventId));
        SignInAsScheduler(transaction, testDb, helper);
        auto mail = helper.GetMailHelper();
        const size_t before = mail->GetMessages().size();

        crow::response first = RunJob(helper, "notify_feedback_queue");
        ASSERT_EQ(first.code, 200) << first.body;
        const Json::Value counts = Json::Value::FromText(first.body);
        EXPECT_EQ(counts["workers"].Get<int64_t>(), 1);  // the scheduler isn't one
        EXPECT_EQ(counts["emails_sent"].Get<int64_t>(), 1);
        EXPECT_EQ(counts["emails_failed"].Get<int64_t>(), 0);
        EXPECT_EQ(counts["items_told"].Get<int64_t>(), 1);
        ASSERT_EQ(mail->GetMessages().size(), before + 1);
        EXPECT_EQ(mail->GetMessages().back().GetTo()[0].address, "events@example.com");
        EXPECT_EQ(mail->GetMessages().back().GetSubject(), "New on Feedback: Reported closed: Board Game Night");

        crow::response again = RunJob(helper, "notify_feedback_queue");
        ASSERT_EQ(again.code, 200) << again.body;
        EXPECT_EQ(Json::Value::FromText(again.body)["emails_sent"].Get<int64_t>(), 0);
        EXPECT_EQ(mail->GetMessages().size(), before + 1);
    });
    Auth::ServerConfig::Shutdown();
}

TEST(AdminFeedbackJobsTest, ThePurgeJobDropsWhatWasDecidedLongAgo) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ThePurgeJobDropsWhatWasDecidedLongAgo", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        DatabaseHelper db = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t curatorId = FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com");
        TableHelpers::ListingReports reports(db);
        const int64_t old = reports.Insert(
            transaction, ListingTest::MakeReport("closed", DbSchema::kListingReportsVenueId, listings.venueId));
        const int64_t waiting = reports.Insert(transaction, ListingTest::MakeReport("tip", "", 0));
        ASSERT_TRUE(reports.Decide(transaction, old, "resolved", curatorId, "", false));
        transaction.RunSqlStatement(
            "UPDATE listing_reports SET reviewed_us = $1 WHERE id = $2",
            StringFromInt(FeedbackTest::DbNowUs(transaction) - 400 * Feedback::kDayUs), StringFromInt(old));
        SignInAsScheduler(transaction, testDb, helper);

        crow::response resp = RunJob(helper, "purge_old_feedback");
        ASSERT_EQ(resp.code, 200) << resp.body;
        const Json::Value counts = Json::Value::FromText(resp.body);
        EXPECT_EQ(counts["deleted"].Get<int64_t>(), 1);
        EXPECT_EQ(counts["keep_days"].Get<int64_t>(), 365);
        EXPECT_TRUE(reports.GetById(transaction, old).empty());
        EXPECT_FALSE(reports.GetById(transaction, waiting).empty());
    });
    Auth::ServerConfig::Shutdown();
}

}  // namespace
}  // namespace Endpoints
