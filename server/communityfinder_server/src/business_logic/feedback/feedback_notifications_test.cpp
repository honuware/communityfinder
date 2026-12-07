#include "business_logic/feedback/feedback_notifications.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/feedback/feedback_test_support.h"
#include "db_schema/events.h"
#include "db_schema/guide_pages.h"
#include "db_schema/listing_reports.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "test/src/util/database_test_helper.h"
#include "util/mail/mail_helper_test_util.h"
#include "util/secrets/secrets_helper.h"
#include "util/types.h"

// CM1 §3.6 — who works the queue, the emails that tell them, each worker's
// pace, and the nightly clean-up.
namespace Feedback {
namespace {

using DbSchema::kListingReportsEventId;
using DbSchema::kListingReportsOrganizationId;
using DbSchema::kListingReportsVenueId;
using FeedbackTest::DbNowUs;

int64_t AddReport(Transaction& transaction, DatabaseHelper db, std::string_view kind,
                  std::string_view column, int64_t targetId) {
    return TableHelpers::ListingReports(db).Insert(transaction, ListingTest::MakeReport(kind, column, targetId));
}

// A confirmed curator holding manage_events, and a guide editor holding
// manage_guide.
struct Staff {
    int64_t eventsCuratorId = 0;
    int64_t guideEditorId = 0;
};

Staff AddStaff(Transaction& transaction, DatabaseHelper db) {
    Staff staff;
    const int64_t curatorRole = FeedbackTest::AddRoleWith(transaction, db, "curator", DbSchema::kPermissionManageEvents);
    const int64_t guideRole = FeedbackTest::AddRoleWith(transaction, db, "guide_editor", DbSchema::kPermissionManageGuide);
    staff.eventsCuratorId = FeedbackTest::AddConfirmedPerson(transaction, db, "events@example.com", "Eve", "Events");
    staff.guideEditorId = FeedbackTest::AddConfirmedPerson(transaction, db, "guide@example.com", "Gus", "Guide");
    FeedbackTest::AddToRole(transaction, db, staff.eventsCuratorId, curatorRole);
    FeedbackTest::AddToRole(transaction, db, staff.guideEditorId, guideRole);
    return staff;
}

std::vector<std::string> SubjectsTo(const ::Mail::Test::TestMailHelperPtr& mail, std::string_view address) {
    std::vector<std::string> subjects;
    for (const ::Mail::MailMessage& message : mail->GetMessages()) {
        if (message.GetTo().size() == 1 && message.GetTo()[0].address == address) {
            subjects.push_back(message.GetSubject());
        }
    }
    return subjects;
}

TEST(FeedbackNotificationsTest, TheWorkersAreConfirmedHoldersOfEitherPermission) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheWorkersAreConfirmedHoldersOfEitherPermission", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        FeedbackNotifications notifications(db);
        EXPECT_TRUE(notifications.Workers(transaction).empty());

        Staff staff = AddStaff(transaction, db);
        const int64_t curatorRole = FeedbackTest::AddRoleWith(transaction, db, "admin", DbSchema::kPermissionManageEvents);
        const int64_t guideRole = FeedbackTest::AddRoleWith(transaction, db, "guide_admin", DbSchema::kPermissionManageGuide);
        const int64_t otherRole = FeedbackTest::AddRoleWith(transaction, db, "volunteer", "manage_volunteers");
        // Both, through two roles: once, with both domains.
        const int64_t adminId = FeedbackTest::AddConfirmedPerson(transaction, db, "admin@example.com", "Ada", "Admin");
        FeedbackTest::AddToRole(transaction, db, adminId, curatorRole);
        FeedbackTest::AddToRole(transaction, db, adminId, guideRole);
        // An unconfirmed address, and another permission, are left out.
        FeedbackTest::AddToRole(transaction, db, ListingTest::AddPerson(transaction, db, "unconfirmed@example.com"), curatorRole);
        FeedbackTest::AddToRole(transaction, db,
            FeedbackTest::AddConfirmedPerson(transaction, db, "volunteer@example.com"), otherRole);

        std::vector<QueueWorker> workers = notifications.Workers(transaction);
        ASSERT_EQ(workers.size(), 3u);
        for (const QueueWorker& worker : workers) {
            if (worker.personId == staff.eventsCuratorId) {
                EXPECT_EQ(worker.email, "events@example.com");
                EXPECT_EQ(worker.name, "Eve Events");
                EXPECT_TRUE(worker.domains.events);
                EXPECT_FALSE(worker.domains.guide);
            } else if (worker.personId == staff.guideEditorId) {
                EXPECT_FALSE(worker.domains.events);
                EXPECT_TRUE(worker.domains.guide);
            } else {
                EXPECT_EQ(worker.personId, adminId);
                EXPECT_TRUE(worker.domains.events);
                EXPECT_TRUE(worker.domains.guide);
            }
        }
    });
}

TEST(FeedbackNotificationsTest, AWorkersPaceIsHourlyUntilTheyChoose) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AWorkersPaceIsHourlyUntilTheyChoose", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Staff staff = AddStaff(transaction, db);
        FeedbackNotifications notifications(db);

        EXPECT_EQ(notifications.GetEmailPace(transaction, staff.eventsCuratorId), "hourly");
        for (std::string_view pace : { "every_item", "daily", "none", "hourly" }) {
            ASSERT_TRUE(notifications.SetEmailPace(transaction, staff.eventsCuratorId, pace, 5).ok) << pace;
            EXPECT_EQ(notifications.GetEmailPace(transaction, staff.eventsCuratorId), pace);
        }
        FeedbackResult bad = notifications.SetEmailPace(transaction, staff.eventsCuratorId, "weekly", 5);
        EXPECT_EQ(bad.errorCode, kFeedbackErrorBadValue);
        EXPECT_EQ(bad.errorField, "pace");
        EXPECT_EQ(notifications.GetEmailPace(transaction, staff.guideEditorId), "hourly");
    });
}

TEST(FeedbackNotificationsTest, AWorkersFirstRunStartsFromNow) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AWorkersFirstRunStartsFromNow", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        FeedbackTest::SetSiteAddress(transaction, *secrets);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        AddStaff(transaction, db);
        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        FeedbackNotifications notifications(db);
        // A backlog from before they worked the queue.
        AddReport(transaction, db, "closed", kListingReportsVenueId, listings.venueId);

        NotificationCounts counts = notifications.RunFeedbackNotifications(transaction, *secrets, mail, DbNowUs(transaction));
        EXPECT_EQ(counts.workers, 2);
        EXPECT_EQ(counts.emailsSent, 0);
        EXPECT_TRUE(mail->GetMessages().empty());
    });
}

TEST(FeedbackNotificationsTest, EveryItemSendsOneEmailForEachNewThing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("EveryItemSendsOneEmailForEachNewThing", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        FeedbackTest::SetSiteAddress(transaction, *secrets);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        Staff staff = AddStaff(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        FeedbackNotifications notifications(db);
        ASSERT_TRUE(notifications.SetEmailPace(transaction, staff.eventsCuratorId, "every_item", DbNowUs(transaction)).ok);
        ASSERT_TRUE(notifications.SetEmailPace(transaction, staff.guideEditorId, "every_item", DbNowUs(transaction)).ok);

        AddReport(transaction, db, "closed", kListingReportsEventId, listings.eventId);
        AddReport(transaction, db, "new_info", kListingReportsOrganizationId, listings.organizationId);
        AddReport(transaction, db, "tip", "", 0);
        FeedbackTest::AddClaim(transaction, db, ownerId, { ListingTargetType::kVenue, listings.venueId }, "pending");
        // CM3's email has gone already; the queue doesn't tell it twice.
        AddReport(transaction, db, "photo_removal", kListingReportsEventId, listings.eventId);
        // Decided before the run: nothing to do.
        const int64_t decided = AddReport(transaction, db, "moved", kListingReportsVenueId, listings.venueId);
        ASSERT_TRUE(TableHelpers::ListingReports(db).Decide(transaction, decided, "dismissed", ownerId, "", false));

        NotificationCounts counts = notifications.RunFeedbackNotifications(transaction, *secrets, mail, DbNowUs(transaction));
        EXPECT_EQ(counts.emailsSent, 6);
        EXPECT_EQ(counts.emailsFailed, 0);
        EXPECT_EQ(SubjectsTo(mail, "events@example.com"), (std::vector<std::string>{
            "New on Feedback: Reported closed: Board Game Night",
            "New on Feedback: A tip",
            "New on Feedback: A claim: The Cuff",
        }));
        EXPECT_EQ(SubjectsTo(mail, "guide@example.com"), (std::vector<std::string>{
            "New on Feedback: Something new: Rain City League",
            "New on Feedback: A tip",
            "New on Feedback: A claim: The Cuff",
        }));
        // Never the sender's words or address.
        for (const ::Mail::MailMessage& message : mail->GetMessages()) {
            EXPECT_EQ(message.GetBodyHtml().find("It closed last month."), std::string::npos);
            EXPECT_NE(message.GetBodyHtml().find("https://example.org/admin/feedback"), std::string::npos);
        }

        // Told once.
        const size_t sent = mail->GetMessages().size();
        EXPECT_EQ(notifications.RunFeedbackNotifications(transaction, *secrets, mail, DbNowUs(transaction)).emailsSent, 0);
        EXPECT_EQ(mail->GetMessages().size(), sent);
    });
}

TEST(FeedbackNotificationsTest, HourlyAndDailyGatherWhatCameInBetween) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("HourlyAndDailyGatherWhatCameInBetween", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        FeedbackTest::SetSiteAddress(transaction, *secrets);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        Staff staff = AddStaff(transaction, db);
        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        FeedbackNotifications notifications(db);
        ASSERT_TRUE(notifications.SetEmailPace(transaction, staff.eventsCuratorId, "hourly", DbNowUs(transaction)).ok);
        ASSERT_TRUE(notifications.SetEmailPace(transaction, staff.guideEditorId, "daily", DbNowUs(transaction)).ok);

        // The first item goes at once: nothing has been sent yet.
        AddReport(transaction, db, "closed", kListingReportsVenueId, listings.venueId);
        const int64_t first = DbNowUs(transaction);
        notifications.RunFeedbackNotifications(transaction, *secrets, mail, first);
        EXPECT_EQ(SubjectsTo(mail, "events@example.com"),
                  std::vector<std::string>{ "New on Feedback: Reported closed: The Cuff" });
        EXPECT_EQ(SubjectsTo(mail, "guide@example.com"),
                  std::vector<std::string>{ "New on Feedback: Reported closed: The Cuff" });

        // The next ones wait for the hour (or the day) to pass.
        AddReport(transaction, db, "moved", kListingReportsVenueId, listings.venueId);
        AddReport(transaction, db, "tip", "", 0);
        notifications.RunFeedbackNotifications(transaction, *secrets, mail, DbNowUs(transaction));
        EXPECT_EQ(mail->GetMessages().size(), 2u);

        notifications.RunFeedbackNotifications(transaction, *secrets, mail, first + kHourUs);
        ASSERT_EQ(SubjectsTo(mail, "events@example.com").size(), 2u);
        EXPECT_EQ(SubjectsTo(mail, "events@example.com")[1], "2 new on Feedback");
        EXPECT_EQ(SubjectsTo(mail, "guide@example.com").size(), 1u);
        const ::Mail::MailMessage& list = mail->GetMessages().back();
        EXPECT_NE(list.GetBodyHtml().find("<li>Reported moved: The Cuff</li>"), std::string::npos);
        EXPECT_NE(list.GetBodyHtml().find("<li>A tip</li>"), std::string::npos);

        notifications.RunFeedbackNotifications(transaction, *secrets, mail, first + kDayUs);
        ASSERT_EQ(SubjectsTo(mail, "guide@example.com").size(), 2u);
        EXPECT_EQ(SubjectsTo(mail, "guide@example.com")[1], "2 new on Feedback");
        EXPECT_EQ(SubjectsTo(mail, "events@example.com").size(), 2u);
    });
}

TEST(FeedbackNotificationsTest, NoneMarksItemsToldWithoutAnEmail) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("NoneMarksItemsToldWithoutAnEmail", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        FeedbackTest::SetSiteAddress(transaction, *secrets);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        Staff staff = AddStaff(transaction, db);
        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        FeedbackNotifications notifications(db);
        ASSERT_TRUE(notifications.SetEmailPace(transaction, staff.eventsCuratorId, "none", DbNowUs(transaction)).ok);

        AddReport(transaction, db, "closed", kListingReportsEventId, listings.eventId);
        NotificationCounts counts = notifications.RunFeedbackNotifications(transaction, *secrets, mail, DbNowUs(transaction));
        EXPECT_EQ(counts.emailsSent, 0);
        EXPECT_EQ(counts.itemsTold, 1);

        // Switching back doesn't bring the old ones.
        ASSERT_TRUE(notifications.SetEmailPace(transaction, staff.eventsCuratorId, "every_item", DbNowUs(transaction)).ok);
        EXPECT_EQ(notifications.RunFeedbackNotifications(transaction, *secrets, mail, DbNowUs(transaction)).emailsSent, 0);
        EXPECT_TRUE(mail->GetMessages().empty());
    });
}

TEST(FeedbackNotificationsTest, AFailedEmailRaisesAnAlertAndIsNotRetried) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AFailedEmailRaisesAnAlertAndIsNotRetried", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        FeedbackTest::SetSiteAddress(transaction, *secrets);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        Staff staff = AddStaff(transaction, db);
        FeedbackNotifications notifications(db);
        ASSERT_TRUE(notifications.SetEmailPace(transaction, staff.eventsCuratorId, "every_item", DbNowUs(transaction)).ok);

        AddReport(transaction, db, "closed", kListingReportsEventId, listings.eventId);
        AddReport(transaction, db, "moved", kListingReportsEventId, listings.eventId);
        NotificationCounts counts = notifications.RunFeedbackNotifications(transaction, *secrets, nullptr, DbNowUs(transaction));
        EXPECT_EQ(counts.emailsSent, 0);
        EXPECT_EQ(counts.emailsFailed, 1);
        const std::vector<std::string> alerts = FeedbackTest::AlertDescriptions(transaction, db);
        ASSERT_EQ(alerts.size(), 1u);
        EXPECT_NE(alerts[0].find("events@example.com"), std::string::npos);

        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        EXPECT_EQ(notifications.RunFeedbackNotifications(transaction, *secrets, mail, DbNowUs(transaction)).emailsSent, 0);
    });
}

TEST(FeedbackNotificationsTest, TheCleanUpKeepsNewReportsAndEveryClaim) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheCleanUpKeepsNewReportsAndEveryClaim", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t curatorId = FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com");
        TableHelpers::ListingReports reports(db);
        const int64_t now = DbNowUs(transaction);
        const int64_t oldDecided = AddReport(transaction, db, "closed", kListingReportsVenueId, listings.venueId);
        const int64_t recentDecided = AddReport(transaction, db, "moved", kListingReportsVenueId, listings.venueId);
        const int64_t oldNew = AddReport(transaction, db, "tip", "", 0);
        ASSERT_TRUE(reports.Decide(transaction, oldDecided, "resolved", curatorId, "", false));
        ASSERT_TRUE(reports.Decide(transaction, recentDecided, "dismissed", curatorId, "", false));
        transaction.RunSqlStatement("UPDATE listing_reports SET reviewed_us = $1 WHERE id = $2",
                                    StringFromInt(now - 366 * kDayUs), StringFromInt(oldDecided));
        transaction.RunSqlStatement("UPDATE listing_reports SET reviewed_us = $1 WHERE id = $2",
                                    StringFromInt(now - 364 * kDayUs), StringFromInt(recentDecided));
        transaction.RunSqlStatement("UPDATE listing_reports SET created_us = $1 WHERE id = $2",
                                    StringFromInt(now - 900 * kDayUs), StringFromInt(oldNew));
        const int64_t claimId = FeedbackTest::AddClaim(transaction, db, curatorId,
            { ListingTargetType::kVenue, listings.venueId }, "rejected");
        transaction.RunSqlStatement("UPDATE listing_claims SET reviewed_us = $1 WHERE id = $2",
                                    StringFromInt(now - 900 * kDayUs), StringFromInt(claimId));
        FeedbackNotifications notifications(db);

        PurgeCounts counts = notifications.PurgeOldFeedback(transaction, *secrets, now);
        EXPECT_EQ(counts.keepDays, 365);
        EXPECT_EQ(counts.deleted, 1);
        EXPECT_TRUE(reports.GetById(transaction, oldDecided).empty());
        EXPECT_FALSE(reports.GetById(transaction, recentDecided).empty());
        EXPECT_FALSE(reports.GetById(transaction, oldNew).empty());
        EXPECT_EQ(transaction.RunSqlStatementReturningOneValue(
                      "SELECT COUNT(*) FROM listing_claims WHERE id = $1", StringFromInt(claimId)), "1");
    });
}

TEST(FeedbackNotificationsTest, TheWorkersEmailEscapesListingNames) {
    WorkerEmail one = RenderWorkerEmail({ { "owner_update", "<b>{intro}</b> Bar", 1 } }, "every_item", "Community Finder", "https://example.org");
    EXPECT_EQ(one.subject, "New on Feedback: An owner's update: <b>{intro}</b> Bar");
    EXPECT_NE(one.bodyHtml.find("<li>An owner&#39;s update: &lt;b&gt;&#123;intro&#125;&lt;/b&gt; Bar</li>"), std::string::npos);
    EXPECT_NE(one.bodyHtml.find("There's something new on Community Finder's Feedback page:"), std::string::npos);
    EXPECT_NE(one.bodyHtml.find("href=\"https://example.org/admin/feedback\""), std::string::npos);

    WorkerEmail list = RenderWorkerEmail({ { "tip", "", 1 }, { "claim", "The Cuff", 2 } }, "hourly", "Community Finder", "https://example.org");
    EXPECT_EQ(list.subject, "2 new on Feedback");
    EXPECT_NE(list.bodyHtml.find("There are 2 new items"), std::string::npos);
    EXPECT_NE(list.bodyHtml.find("<li>A tip</li>\r\n<li>A claim: The Cuff</li>"), std::string::npos);
}

// Found in the 12/5 live walkthrough: the pace line went by the item count, so
// an hourly worker with one new item read "for each new item".
TEST(FeedbackNotificationsTest, TheWorkersEmailNamesThePaceTheyChose) {
    const std::vector<NewItem> one = { { "tip", "", 1 } };
    const std::vector<NewItem> two = { { "tip", "", 1 }, { "claim", "The Cuff", 2 } };
    auto paceLine = [](const WorkerEmail& email) {
        const size_t start = email.bodyHtml.find("You get these emails ");
        return start == std::string::npos ? std::string()
                                          : email.bodyHtml.substr(start, email.bodyHtml.find('.', start) - start);
    };
    EXPECT_EQ(paceLine(RenderWorkerEmail(one, "every_item", "Site", "https://example.org")),
              "You get these emails for each new item");
    EXPECT_EQ(paceLine(RenderWorkerEmail(one, "hourly", "Site", "https://example.org")),
              "You get these emails at most once an hour");
    EXPECT_EQ(paceLine(RenderWorkerEmail(two, "hourly", "Site", "https://example.org")),
              "You get these emails at most once an hour");
    EXPECT_EQ(paceLine(RenderWorkerEmail(one, "daily", "Site", "https://example.org")),
              "You get these emails at most once a day");
}

}  // namespace
}  // namespace Feedback
