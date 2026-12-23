#include "business_logic/feedback/feedback_queue_helper.h"

#include <map>
#include <set>
#include <string>

#include <gtest/gtest.h>

#include "business_logic/feedback/feedback_test_support.h"
#include "db_schema/listing_reports.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "test/src/util/database_test_helper.h"
#include "util/mail/mail_helper_test_util.h"
#include "util/secrets/secrets_helper.h"
#include "util/types.h"

// CM1 §3.5 — the curators' queue: what each curator sees, deciding, the
// verified stamp, "let them know", hand-added tips and the dashboard counts.
namespace Feedback {
namespace {

using DbSchema::kListingReportsEventId;
using DbSchema::kListingReportsOrganizationId;
using DbSchema::kListingReportsServiceListingId;
using DbSchema::kListingReportsVenueId;
using FeedbackTest::ReportColumn;

constexpr FeedbackDomains kEventsOnly{ true, false };
constexpr FeedbackDomains kGuideOnly{ false, true };
constexpr FeedbackDomains kBoth{ true, true };

int64_t AddReport(Transaction& transaction, DatabaseHelper db, std::string_view kind,
                  std::string_view column, int64_t targetId, const KeyValueTable& extra = {}) {
    KeyValueTable values = ListingTest::MakeReport(kind, column, targetId);
    for (const auto& [key, value] : extra) values[key] = value;
    return TableHelpers::ListingReports(db).Insert(transaction, values);
}

std::set<int64_t> Ids(const KeyValueTableArray& rows) {
    std::set<int64_t> ids;
    for (const KeyValueTable& row : rows) ids.insert(std::stoll(row.at("id")));
    return ids;
}

// "" while it's never been verified (NULL).
std::string LastVerified(Transaction& transaction, std::string_view table, int64_t id) {
    return transaction.RunSqlStatementReturningOneValue(
        "SELECT COALESCE(last_verified_at_us::TEXT, '') FROM " + std::string(table) + " WHERE id = $1",
        StringFromInt(id));
}

TEST(FeedbackQueueHelperTest, EachCuratorSeesTheirDomains) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("EachCuratorSeesTheirDomains", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t memberId = ListingTest::AddPerson(transaction, db, "member@example.com");
        const int64_t eventReport = AddReport(transaction, db, "closed", kListingReportsEventId, listings.eventId);
        const int64_t orgReport = AddReport(transaction, db, "new_info", kListingReportsOrganizationId, listings.organizationId,
            { { std::string(DbSchema::kListingReportsPersonId), StringFromInt(memberId) },
              { std::string(DbSchema::kListingReportsFromMember), "true" } });
        const int64_t venueReport = AddReport(transaction, db, "moved", kListingReportsVenueId, listings.venueId);
        const int64_t tip = AddReport(transaction, db, "tip", "", 0);
        const int64_t healthReport = AddReport(transaction, db, "out_of_date", kListingReportsServiceListingId, listings.healthListingId);
        FeedbackQueueHelper queue(db);

        EXPECT_EQ(Ids(queue.ListReports(transaction, { 1, kEventsOnly }, "", false, 50, 0)),
                  (std::set<int64_t>{ eventReport, venueReport, tip }));
        EXPECT_EQ(Ids(queue.ListReports(transaction, { 1, kGuideOnly }, "", false, 50, 0)),
                  (std::set<int64_t>{ orgReport, venueReport, tip, healthReport }));
        EXPECT_EQ(Ids(queue.ListReports(transaction, { 1, kBoth }, "", true, 50, 0)),
                  (std::set<int64_t>{ orgReport }));
        EXPECT_TRUE(queue.ListReports(transaction, { 1, kBoth }, "resolved", false, 50, 0).empty());
        EXPECT_TRUE(queue.ListReports(transaction, { 1, FeedbackDomains{} }, "", false, 50, 0).empty());

        for (const KeyValueTable& row : queue.ListReports(transaction, { 1, kEventsOnly }, "new", false, 50, 0)) {
            if (row.at("id") == StringFromInt(eventReport)) {
                EXPECT_EQ(row.at("target_type"), "event");
                EXPECT_EQ(row.at("target_name"), "Board Game Night");
                EXPECT_EQ(row.at("target_path"), "/events/" + StringFromInt(listings.eventId));
            } else if (row.at("id") == StringFromInt(tip)) {
                EXPECT_EQ(row.at("target_type"), "");
                EXPECT_EQ(row.at("target_name"), "");
            }
        }
    });
}

TEST(FeedbackQueueHelperTest, TheClaimsListNamesTheClaimant) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheClaimsListNamesTheClaimant", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@bar.example", "Olive", "Owner");
        const int64_t seriesClaim = FeedbackTest::AddClaim(transaction, db, ownerId,
            { ListingTargetType::kSeries, listings.seriesId }, "pending");
        const int64_t orgClaim = FeedbackTest::AddClaim(transaction, db, ownerId,
            { ListingTargetType::kOrganization, listings.organizationId }, "pending");
        FeedbackQueueHelper queue(db);

        KeyValueTableArray events = queue.ListClaims(transaction, { 1, kEventsOnly }, "pending");
        ASSERT_EQ(events.size(), 1u);
        EXPECT_EQ(events[0].at("id"), StringFromInt(seriesClaim));
        EXPECT_EQ(events[0].at("claimant_name"), "Olive Owner");
        EXPECT_EQ(events[0].at("claimant_email"), "owner@bar.example");
        EXPECT_EQ(events[0].at("target_name"), "Board Game Night");
        EXPECT_EQ(Ids(queue.ListClaims(transaction, { 1, kGuideOnly }, "")), (std::set<int64_t>{ orgClaim }));
        EXPECT_TRUE(queue.ListClaims(transaction, { 1, kBoth }, "approved").empty());
    });
}

TEST(FeedbackQueueHelperTest, ResolvingStampsTheListingOnlyWhenAsked) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ResolvingStampsTheListingOnlyWhenAsked", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t curatorId = FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com");
        const FeedbackWorker curator{ curatorId, kBoth };
        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        FeedbackQueueHelper queue(db);
        const std::string before = LastVerified(transaction, "organizations", listings.organizationId);

        ResolveRequest bad;
        bad.outcome = "fixed";
        const int64_t orgReport = AddReport(transaction, db, "new_info", kListingReportsOrganizationId, listings.organizationId);
        EXPECT_EQ(queue.Resolve(transaction, *secrets, mail, orgReport, bad, curator, 5).errorCode, kFeedbackErrorBadValue);

        // Dismissing never stamps, even when ticked.
        ResolveRequest dismiss;
        dismiss.outcome = "dismissed";
        dismiss.stampVerified = true;
        dismiss.notes = " Nothing to change. ";
        ASSERT_TRUE(queue.Resolve(transaction, *secrets, mail, orgReport, dismiss, curator, 1790000000000000).ok);
        EXPECT_EQ(ReportColumn(transaction, db, orgReport, DbSchema::kListingReportsStatus), "dismissed");
        EXPECT_EQ(ReportColumn(transaction, db, orgReport, DbSchema::kListingReportsVerifiedStamped), "f");
        EXPECT_EQ(ReportColumn(transaction, db, orgReport, DbSchema::kListingReportsReviewNotes), "Nothing to change.");
        EXPECT_EQ(ReportColumn(transaction, db, orgReport, DbSchema::kListingReportsReviewedByPersonId), StringFromInt(curatorId));
        EXPECT_EQ(LastVerified(transaction, "organizations", listings.organizationId), before);
        // Decided once.
        EXPECT_EQ(queue.Resolve(transaction, *secrets, mail, orgReport, dismiss, curator, 5).errorCode, kFeedbackErrorNotEditable);

        ResolveRequest resolve;
        resolve.outcome = "resolved";
        const int64_t unstamped = AddReport(transaction, db, "new_info", kListingReportsOrganizationId, listings.organizationId);
        ASSERT_TRUE(queue.Resolve(transaction, *secrets, mail, unstamped, resolve, curator, 1790000000000000).ok);
        EXPECT_EQ(LastVerified(transaction, "organizations", listings.organizationId), before);

        resolve.stampVerified = true;
        const int64_t stamped = AddReport(transaction, db, "new_info", kListingReportsOrganizationId, listings.organizationId);
        ASSERT_TRUE(queue.Resolve(transaction, *secrets, mail, stamped, resolve, curator, 1790000000000000).ok);
        EXPECT_EQ(ReportColumn(transaction, db, stamped, DbSchema::kListingReportsVerifiedStamped), "t");
        EXPECT_EQ(LastVerified(transaction, "organizations", listings.organizationId), "1790000000000000");

        // An event has no stamp.
        const int64_t eventReport = AddReport(transaction, db, "closed", kListingReportsEventId, listings.eventId);
        ASSERT_TRUE(queue.Resolve(transaction, *secrets, mail, eventReport, resolve, curator, 1790000000000000).ok);
        EXPECT_EQ(ReportColumn(transaction, db, eventReport, DbSchema::kListingReportsVerifiedStamped), "f");

        // Outside the curator's domains it isn't there.
        const int64_t guideReport = AddReport(transaction, db, "new_info", kListingReportsOrganizationId, listings.organizationId);
        EXPECT_EQ(queue.Resolve(transaction, *secrets, mail, guideReport, resolve, { curatorId, kEventsOnly }, 5).errorCode,
                  kFeedbackErrorNotFound);
        EXPECT_EQ(queue.Resolve(transaction, *secrets, mail, 999999999, resolve, curator, 5).errorCode, kFeedbackErrorNotFound);
        EXPECT_EQ(ReportColumn(transaction, db, guideReport, DbSchema::kListingReportsStatus), "new");
        // Nobody asked to be told.
        EXPECT_TRUE(mail->GetMessages().empty());
    });
}

TEST(FeedbackQueueHelperTest, LetThemKnowGoesWhereTheSenderCanBeReached) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("LetThemKnowGoesWhereTheSenderCanBeReached", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        FeedbackTest::SetSiteAddress(transaction, *secrets);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t curatorId = FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com");
        const int64_t memberId = FeedbackTest::AddConfirmedPerson(transaction, db, "member@example.com", "Mo", "Member");
        const int64_t unconfirmedId = ListingTest::AddPerson(transaction, db, "unconfirmed@example.com");
        const FeedbackWorker curator{ curatorId, kBoth };
        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        FeedbackQueueHelper queue(db);
        ResolveRequest resolve;
        resolve.outcome = "resolved";
        resolve.notify = true;
        resolve.notes = "Updated the hours.";

        // The address they gave.
        const int64_t given = AddReport(transaction, db, "out_of_date", kListingReportsVenueId, listings.venueId,
            { { std::string(DbSchema::kListingReportsReplyEmail), "visitor@example.com" } });
        FeedbackResult first = queue.Resolve(transaction, *secrets, mail, given, resolve, curator, 5);
        ASSERT_TRUE(first.ok);
        EXPECT_TRUE(first.emailed);
        ASSERT_EQ(mail->GetMessages().size(), 1u);
        EXPECT_EQ(mail->GetMessages()[0].GetTo()[0].address, "visitor@example.com");
        EXPECT_EQ(mail->GetMessages()[0].GetSubject(), "About your note on The Cuff");
        EXPECT_NE(mail->GetMessages()[0].GetBodyHtml().find("We've acted on it."), std::string::npos);
        EXPECT_NE(mail->GetMessages()[0].GetBodyHtml().find("Updated the hours."), std::string::npos);

        // Their confirmed account's.
        const int64_t member = AddReport(transaction, db, "tip", "", 0,
            { { std::string(DbSchema::kListingReportsPersonId), StringFromInt(memberId) } });
        ResolveRequest dismiss = resolve;
        dismiss.outcome = "dismissed";
        FeedbackResult second = queue.Resolve(transaction, *secrets, mail, member, dismiss, curator, 5);
        ASSERT_TRUE(second.emailed);
        ASSERT_EQ(mail->GetMessages().size(), 2u);
        EXPECT_EQ(mail->GetMessages()[1].GetTo()[0].address, "member@example.com");
        EXPECT_EQ(mail->GetMessages()[1].GetTo()[0].name, "Mo Member");
        EXPECT_EQ(mail->GetMessages()[1].GetSubject(), "About your tip");
        EXPECT_NE(mail->GetMessages()[1].GetBodyHtml().find("We didn't change anything this time."), std::string::npos);

        // Nowhere to reach them: decided, and no email.
        const int64_t unreachable = AddReport(transaction, db, "out_of_date", kListingReportsVenueId, listings.venueId,
            { { std::string(DbSchema::kListingReportsPersonId), StringFromInt(unconfirmedId) } });
        FeedbackResult third = queue.Resolve(transaction, *secrets, mail, unreachable, resolve, curator, 5);
        EXPECT_TRUE(third.ok);
        EXPECT_FALSE(third.emailed);
        const int64_t anonymous = AddReport(transaction, db, "out_of_date", kListingReportsVenueId, listings.venueId);
        EXPECT_FALSE(queue.Resolve(transaction, *secrets, mail, anonymous, resolve, curator, 5).emailed);
        EXPECT_EQ(mail->GetMessages().size(), 2u);

        // The mail failing leaves the decision and raises an alert.
        const int64_t failing = AddReport(transaction, db, "out_of_date", kListingReportsVenueId, listings.venueId,
            { { std::string(DbSchema::kListingReportsReplyEmail), "visitor@example.com" } });
        FeedbackResult failed = queue.Resolve(transaction, *secrets, nullptr, failing, resolve, curator, 5);
        EXPECT_TRUE(failed.ok);
        EXPECT_FALSE(failed.emailed);
        EXPECT_EQ(ReportColumn(transaction, db, failing, DbSchema::kListingReportsStatus), "resolved");
        const std::vector<std::string> alerts = FeedbackTest::AlertDescriptions(transaction, db);
        ASSERT_EQ(alerts.size(), 1u);
        EXPECT_NE(alerts[0].find("Feedback item #" + StringFromInt(failing)), std::string::npos);
    });
}

// Found in the 12/5 live walkthrough: a member's report about a health
// listing is from a member but tied to no one, so "Let them know" was offered
// with no one to tell. The queue now says, by the same rule Resolve uses.
// EV7: the curator sees which event it was; the email doesn't say.
TEST(FeedbackQueueHelperTest, TheEmailDoesNotNameAHiddenAdultEvent) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheEmailDoesNotNameAHiddenAdultEvent", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        FeedbackTest::SetSiteAddress(transaction, *secrets);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        transaction.RunSqlStatement("UPDATE events SET adult = TRUE WHERE id = $1", StringFromInt(listings.eventId));
        const FeedbackWorker curator{ FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com"), kBoth };
        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        FeedbackQueueHelper queue(db);
        const int64_t report = AddReport(transaction, db, "out_of_date", kListingReportsEventId, listings.eventId,
            { { std::string(DbSchema::kListingReportsReplyEmail), "visitor@example.com" } });
        const KeyValueTableArray waiting = queue.ListReports(transaction, curator, "", false, 50, 0);
        ASSERT_EQ(waiting.size(), 1u);
        EXPECT_EQ(waiting[0].at("target_name"), "Board Game Night");
        ResolveRequest resolve;
        resolve.outcome = "resolved";
        resolve.notify = true;
        ASSERT_TRUE(queue.Resolve(transaction, *secrets, mail, report, resolve, curator, 5).emailed);
        ASSERT_EQ(mail->GetMessages().size(), 1u);
        EXPECT_EQ(mail->GetMessages()[0].GetSubject(), "About your note on a listing");
        EXPECT_EQ(mail->GetMessages()[0].GetBodyHtml().find("Board Game Night"), std::string::npos);

        // The listing's approved owner is told which one it was.
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        FeedbackTest::AddClaim(transaction, db, ownerId, { ListingTargetType::kSeries, listings.seriesId });
        const int64_t owners = AddReport(transaction, db, "out_of_date", kListingReportsEventId, listings.eventId,
            { { std::string(DbSchema::kListingReportsPersonId), StringFromInt(ownerId) },
              { std::string(DbSchema::kListingReportsFromMember), "true" } });
        ASSERT_TRUE(queue.Resolve(transaction, *secrets, mail, owners, resolve, curator, 5).emailed);
        ASSERT_EQ(mail->GetMessages().size(), 2u);
        EXPECT_NE(mail->GetMessages()[1].GetBodyHtml().find("Board Game Night"), std::string::npos);
    });
}

TEST(FeedbackQueueHelperTest, TheQueueSaysWhetherThereIsSomeoneToTell) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheQueueSaysWhetherThereIsSomeoneToTell", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t memberId = FeedbackTest::AddConfirmedPerson(transaction, db, "member@example.com");
        const int64_t unconfirmedId = ListingTest::AddPerson(transaction, db, "unconfirmed@example.com");
        const int64_t given = AddReport(transaction, db, "out_of_date", kListingReportsVenueId, listings.venueId,
            { { std::string(DbSchema::kListingReportsReplyEmail), "visitor@example.com" } });
        const int64_t member = AddReport(transaction, db, "new_info", kListingReportsOrganizationId, listings.organizationId,
            { { std::string(DbSchema::kListingReportsPersonId), StringFromInt(memberId) },
              { std::string(DbSchema::kListingReportsFromMember), "true" } });
        const int64_t unconfirmed = AddReport(transaction, db, "moved", kListingReportsVenueId, listings.venueId,
            { { std::string(DbSchema::kListingReportsPersonId), StringFromInt(unconfirmedId) },
              { std::string(DbSchema::kListingReportsFromMember), "true" } });
        // From a member, but not kept with the account.
        const int64_t health = AddReport(transaction, db, "out_of_date", kListingReportsServiceListingId,
            listings.healthListingId, { { std::string(DbSchema::kListingReportsFromMember), "true" } });
        const int64_t anonymous = AddReport(transaction, db, "closed", kListingReportsVenueId, listings.venueId);

        std::map<int64_t, std::string> canNotify;
        for (const KeyValueTable& row : FeedbackQueueHelper(db).ListReports(transaction, { 1, kBoth }, "", false, 50, 0)) {
            canNotify[std::stoll(row.at("id"))] = row.at(std::string(kReportCanNotifyField));
        }
        EXPECT_EQ(canNotify[given], "t");
        EXPECT_EQ(canNotify[member], "t");
        EXPECT_EQ(canNotify[unconfirmed], "f");
        EXPECT_EQ(canNotify[health], "f");
        EXPECT_EQ(canNotify[anonymous], "f");
    });
}

TEST(FeedbackQueueHelperTest, ACuratorCanAddATipByHand) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ACuratorCanAddATipByHand", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        const int64_t curatorId = FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com");
        const FeedbackWorker curator{ curatorId, kGuideOnly };
        FeedbackQueueHelper queue(db);

        HandTipRequest tip;
        tip.source = "newsletter";
        tip.message = "  A new softball league starts in May. ";
        tip.replyEmail = "reader@example.com";
        FeedbackResult added = queue.AddHandTip(transaction, curator, tip);
        ASSERT_TRUE(added.ok) << added.errorCode;
        EXPECT_EQ(ReportColumn(transaction, db, added.id, DbSchema::kListingReportsKind), "tip");
        EXPECT_EQ(ReportColumn(transaction, db, added.id, DbSchema::kListingReportsSource), "newsletter");
        EXPECT_EQ(ReportColumn(transaction, db, added.id, DbSchema::kListingReportsMessage), "A new softball league starts in May.");
        EXPECT_EQ(ReportColumn(transaction, db, added.id, DbSchema::kListingReportsReplyEmail), "reader@example.com");
        EXPECT_EQ(ReportColumn(transaction, db, added.id, DbSchema::kListingReportsPersonId), "");
        EXPECT_EQ(ReportColumn(transaction, db, added.id, DbSchema::kListingReportsStatus), "new");

        HandTipRequest site = tip;
        site.source = "site";
        EXPECT_EQ(queue.AddHandTip(transaction, curator, site).errorCode, kFeedbackErrorBadValue);
        HandTipRequest empty = tip;
        empty.message = " ";
        EXPECT_EQ(queue.AddHandTip(transaction, curator, empty).errorCode, kFeedbackErrorRequired);
        HandTipRequest badEmail = tip;
        badEmail.replyEmail = "reader";
        EXPECT_EQ(queue.AddHandTip(transaction, curator, badEmail).errorCode, kFeedbackErrorBadEmail);
        EXPECT_EQ(queue.AddHandTip(transaction, { curatorId, FeedbackDomains{} }, tip).errorCode, kFeedbackErrorNotFound);
        HandTipRequest email = tip;
        email.source = "email";
        email.replyEmail = "";
        EXPECT_TRUE(queue.AddHandTip(transaction, curator, email).ok);
    });
}

TEST(FeedbackQueueHelperTest, TheSummaryCountsWhatIsWaiting) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheSummaryCountsWhatIsWaiting", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        AddReport(transaction, db, "closed", kListingReportsEventId, listings.eventId);
        AddReport(transaction, db, "new_info", kListingReportsOrganizationId, listings.organizationId);
        AddReport(transaction, db, "tip", "", 0);
        const int64_t decided = AddReport(transaction, db, "tip", "", 0);
        ASSERT_TRUE(TableHelpers::ListingReports(db).Decide(transaction, decided, "resolved", ownerId, "", false));
        FeedbackTest::AddClaim(transaction, db, ownerId, { ListingTargetType::kSeries, listings.seriesId }, "pending");
        FeedbackTest::AddClaim(transaction, db, ownerId, { ListingTargetType::kVenue, listings.venueId }, "approved");
        FeedbackQueueHelper queue(db);

        FeedbackSummary events = queue.Summary(transaction, { 1, kEventsOnly });
        EXPECT_EQ(events.newReports, 2);
        EXPECT_EQ(events.pendingClaims, 1);
        FeedbackSummary guide = queue.Summary(transaction, { 1, kGuideOnly });
        EXPECT_EQ(guide.newReports, 2);
        EXPECT_EQ(guide.pendingClaims, 0);
        FeedbackSummary both = queue.Summary(transaction, { 1, kBoth });
        EXPECT_EQ(both.newReports, 3);
        EXPECT_EQ(both.pendingClaims, 1);
    });
}

TEST(FeedbackQueueHelperTest, TheLookedEmailEscapesWhatWasTyped) {
    LookedEmail email = RenderLookedEmail(false, "resolved", "The <b>{about}</b> Bar", "<i>{notes}</i>\nDone.",
                                          "Community Finder");
    EXPECT_EQ(email.subject, "About your note on The <b>{about}</b> Bar");
    EXPECT_NE(email.bodyHtml.find("about The &lt;b&gt;&#123;about&#125;&lt;/b&gt; Bar"), std::string::npos);
    EXPECT_NE(email.bodyHtml.find("&lt;i&gt;&#123;notes&#125;&lt;/i&gt;<br>\r\nDone."), std::string::npos);
    EXPECT_EQ(email.bodyHtml.find("<b>"), std::string::npos);

    LookedEmail tip = RenderLookedEmail(true, "dismissed", "", "", "Community Finder");
    EXPECT_EQ(tip.subject, "About your tip");
    EXPECT_NE(tip.bodyHtml.find("about something we should list"), std::string::npos);
    EXPECT_EQ(tip.bodyHtml.find("What we found"), std::string::npos);
}

}  // namespace
}  // namespace Feedback
