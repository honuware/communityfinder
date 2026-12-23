#include "business_logic/feedback/report_helper.h"

#include <functional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/app_secret_keys.h"
#include "business_logic/feedback/feedback_settings.h"
#include "business_logic/feedback/feedback_test_support.h"
#include "db_schema/listing_reports.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "test/src/util/database_test_helper.h"
#include "util/secrets/secrets_helper.h"
#include "util/types.h"

// CM1 §3.3 — reports and tips: the checks, who may send what, the limits, and
// the sender's own changes.
namespace Feedback {
namespace {

using FeedbackTest::ReportColumn;

ReportRequest MakeRequest(std::string_view kind, std::string_view targetType, int64_t targetId) {
    ReportRequest request;
    request.kind = std::string(kind);
    request.targetType = std::string(targetType);
    request.targetId = targetId;
    request.pagePath = "/guide/orgs/rain-city-league";
    request.pageTitle = "Rain City League";
    request.message = "They meet Thursdays now.";
    return request;
}

int64_t CountReports(Transaction& transaction) {
    return std::stoll(transaction.RunSqlStatementReturningOneValue("SELECT COUNT(*) FROM listing_reports"));
}

// Limiters with room to spare: Submit passes the settings' limits itself.
struct Limiters {
    VisitorRateLimiter signedOut{ 1000, 1000, kRateWindowUs };
    VisitorRateLimiter member{ 1000, VisitorRateLimiter::kNoSiteWideCap, kRateWindowUs };
    ReportLimiters Get() { return { signedOut, member }; }
};

const ReportSender kVisitor{ std::nullopt, "198.51.100.1" };

ReportSender Member(int64_t personId) {
    return { personId, "198.51.100.2" };
}

TEST(ReportHelperTest, ASignedOutReportIsStoredAsALead) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ASignedOutReportIsStoredAsALead", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        Limiters limiters;
        ReportHelper helper(db);

        ReportRequest request = MakeRequest("closed", "venue", listings.venueId);
        request.message = "  It closed last month.\n ";
        request.effectiveDateUs = 1790000000000000;
        request.replyEmail = " visitor@example.com ";
        request.pageTitle = " The Cuff ";
        FeedbackResult result = helper.Submit(transaction, *secrets, request, kVisitor, limiters.Get(), 0);
        ASSERT_TRUE(result.ok) << result.errorCode << " " << result.errorMessage;
        EXPECT_FALSE(result.dropped);
        EXPECT_FALSE(result.keptWithAccount);
        ASSERT_GT(result.id, 0);

        auto column = [&](std::string_view name) { return ReportColumn(transaction, db, result.id, name); };
        EXPECT_EQ(column(DbSchema::kListingReportsKind), "closed");
        EXPECT_EQ(column(DbSchema::kListingReportsVenueId), StringFromInt(listings.venueId));
        EXPECT_EQ(column(DbSchema::kListingReportsOrganizationId), "");
        EXPECT_EQ(column(DbSchema::kListingReportsMessage), "It closed last month.");
        EXPECT_EQ(column(DbSchema::kListingReportsPageTitle), "The Cuff");
        EXPECT_EQ(column(DbSchema::kListingReportsEffectiveDateUs), "1790000000000000");
        EXPECT_EQ(column(DbSchema::kListingReportsReplyEmail), "visitor@example.com");
        EXPECT_EQ(column(DbSchema::kListingReportsPersonId), "");
        EXPECT_EQ(column(DbSchema::kListingReportsFromMember), "f");
        EXPECT_EQ(column(DbSchema::kListingReportsFromOwner), "f");
        EXPECT_EQ(column(DbSchema::kListingReportsSource), "site");
        EXPECT_EQ(column(DbSchema::kListingReportsStatus), "new");

        // A tip names nothing.
        ReportRequest tip = MakeRequest("tip", "", 0);
        tip.pagePath = "/tips";
        tip.pageTitle = "Tips";
        FeedbackResult tipResult = helper.Submit(transaction, *secrets, tip, kVisitor, limiters.Get(), 1);
        ASSERT_TRUE(tipResult.ok) << tipResult.errorCode;
        EXPECT_EQ(ReportColumn(transaction, db, tipResult.id, DbSchema::kListingReportsVenueId), "");
    });
}

TEST(ReportHelperTest, AFormThatDoesNotPassSaysWhichFieldAndStoresNothing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AFormThatDoesNotPassSaysWhichFieldAndStoresNothing", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        Limiters limiters;
        ReportHelper helper(db);

        struct Case {
            std::string label;
            std::function<void(ReportRequest&)> change;
            std::string_view code;
            std::string field;
        };
        const std::vector<Case> cases = {
            { "no kind", [](ReportRequest& r) { r.kind = " "; }, kFeedbackErrorRequired, "kind" },
            { "photo removal", [](ReportRequest& r) { r.kind = "photo_removal"; }, kFeedbackErrorBadKind, "kind" },
            { "unknown kind", [](ReportRequest& r) { r.kind = "spam"; }, kFeedbackErrorBadKind, "kind" },
            { "unknown type", [](ReportRequest& r) { r.targetType = "planet"; }, kFeedbackErrorBadTarget, "target_type" },
            { "no id", [](ReportRequest& r) { r.targetId = 0; }, kFeedbackErrorBadTarget, "target_type" },
            { "no such row", [](ReportRequest& r) { r.targetId = 999999999; }, kFeedbackErrorBadTarget, "target_type" },
            { "no target", [](ReportRequest& r) { r.targetType = ""; r.targetId = 0; }, kFeedbackErrorBadTarget, "target_type" },
            { "a tip naming a listing", [](ReportRequest& r) { r.kind = "tip"; }, kFeedbackErrorBadTarget, "target_type" },
            { "no page", [](ReportRequest& r) { r.pagePath = ""; }, kFeedbackErrorRequired, "page_path" },
            { "another site", [](ReportRequest& r) { r.pagePath = "https://elsewhere.example/x"; }, kFeedbackErrorBadPage, "page_path" },
            { "long path", [](ReportRequest& r) { r.pagePath = "/" + std::string(kReportPagePathMaxLength, 'a'); }, kFeedbackErrorTooLong, "page_path" },
            { "no title", [](ReportRequest& r) { r.pageTitle = " "; }, kFeedbackErrorRequired, "page_title" },
            { "long title", [](ReportRequest& r) { r.pageTitle = std::string(kReportPageTitleMaxLength + 1, 'a'); }, kFeedbackErrorTooLong, "page_title" },
            { "no message", [](ReportRequest& r) { r.message = " \n "; }, kFeedbackErrorRequired, "message" },
            { "long message", [](ReportRequest& r) { r.message = std::string(2001, 'a'); }, kFeedbackErrorTooLong, "message" },
            { "a date on out of date", [](ReportRequest& r) { r.kind = "out_of_date"; r.effectiveDateUs = 1790000000000000; }, kFeedbackErrorBadDate, "effective_date_us" },
            { "a zero date", [](ReportRequest& r) { r.kind = "closed"; r.effectiveDateUs = 0; }, kFeedbackErrorBadDate, "effective_date_us" },
            { "not an email", [](ReportRequest& r) { r.replyEmail = "visitor at example"; }, kFeedbackErrorBadEmail, "reply_email" },
            { "long email", [](ReportRequest& r) { r.replyEmail = std::string(kReportReplyEmailMaxLength, 'a') + "@x.io"; }, kFeedbackErrorTooLong, "reply_email" },
        };
        int64_t now = 0;
        for (const Case& c : cases) {
            ReportRequest request = MakeRequest("new_info", "organization", listings.organizationId);
            c.change(request);
            FeedbackResult result = helper.Submit(transaction, *secrets, request, kVisitor, limiters.Get(), ++now);
            EXPECT_FALSE(result.ok) << c.label;
            EXPECT_EQ(result.errorCode, c.code) << c.label;
            EXPECT_EQ(result.errorField, c.field) << c.label;
            EXPECT_FALSE(result.errorMessage.empty()) << c.label;
        }
        EXPECT_EQ(CountReports(transaction), 0);
    });
}

TEST(ReportHelperTest, TheMessageLimitIsTheSettingCountedInCharacters) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheMessageLimitIsTheSettingCountedInCharacters", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        FeedbackSettingsUpdate update;
        update.messageMaxLength = 200;
        ASSERT_TRUE(SaveFeedbackSettings(*secrets, transaction, update).ok);
        Limiters limiters;
        ReportHelper helper(db);

        ReportRequest request = MakeRequest("new_info", "place", listings.placeId);
        request.message = std::string(201, 'a');
        EXPECT_EQ(helper.Submit(transaction, *secrets, request, kVisitor, limiters.Get(), 0).errorCode,
                  kFeedbackErrorTooLong);
        // 200 accented letters are 400 bytes, and still 200 characters.
        request.message.clear();
        for (int i = 0; i < 200; ++i) request.message += "\xC3\xA9";
        EXPECT_TRUE(helper.Submit(transaction, *secrets, request, kVisitor, limiters.Get(), 1).ok);
    });
}

TEST(ReportHelperTest, TheHoneypotAndTheSignedOutSwitch) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheHoneypotAndTheSignedOutSwitch", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t personId = ListingTest::AddPerson(transaction, db, "member@example.com");
        Limiters limiters;
        ReportHelper helper(db);

        // A bot sees success; nothing is stored and nothing counted.
        ReportRequest bot = MakeRequest("closed", "venue", listings.venueId);
        bot.website = "http://spam.example";
        bot.message = "";
        FeedbackResult dropped = helper.Submit(transaction, *secrets, bot, kVisitor, limiters.Get(), 0);
        EXPECT_TRUE(dropped.ok);
        EXPECT_TRUE(dropped.dropped);
        EXPECT_EQ(dropped.id, 0);
        EXPECT_EQ(CountReports(transaction), 0);

        // Pin-down 5: with the switch off, only members.
        FeedbackSettingsUpdate update;
        update.acceptSignedOut = false;
        ASSERT_TRUE(SaveFeedbackSettings(*secrets, transaction, update).ok);
        const ReportRequest request = MakeRequest("closed", "venue", listings.venueId);
        EXPECT_EQ(helper.Submit(transaction, *secrets, request, kVisitor, limiters.Get(), 1).errorCode,
                  kFeedbackErrorSignInRequired);
        EXPECT_TRUE(helper.Submit(transaction, *secrets, request, Member(personId), limiters.Get(), 2).ok);
        EXPECT_EQ(CountReports(transaction), 1);
    });
}

TEST(ReportHelperTest, AMembersReportIsTheirsExceptAboutHealthCare) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AMembersReportIsTheirsExceptAboutHealthCare", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t personId = ListingTest::AddPerson(transaction, db, "member@example.com");
        Limiters limiters;
        ReportHelper helper(db);

        FeedbackResult org = helper.Submit(transaction, *secrets,
            MakeRequest("out_of_date", "organization", listings.organizationId), Member(personId), limiters.Get(), 0);
        ASSERT_TRUE(org.ok) << org.errorCode;
        EXPECT_TRUE(org.keptWithAccount);
        EXPECT_EQ(ReportColumn(transaction, db, org.id, DbSchema::kListingReportsPersonId), StringFromInt(personId));
        EXPECT_EQ(ReportColumn(transaction, db, org.id, DbSchema::kListingReportsFromMember), "t");

        // Pin-down 11: signed in, but never tied to the account, and the
        // result says so, so the form doesn't point them to "Your
        // contributions" (found in the 12/5 live walkthrough).
        FeedbackResult health = helper.Submit(transaction, *secrets,
            MakeRequest("out_of_date", "service_listing", listings.healthListingId), Member(personId), limiters.Get(), 1);
        ASSERT_TRUE(health.ok) << health.errorCode;
        EXPECT_FALSE(health.keptWithAccount);
        EXPECT_EQ(ReportColumn(transaction, db, health.id, DbSchema::kListingReportsPersonId), "");
        EXPECT_EQ(ReportColumn(transaction, db, health.id, DbSchema::kListingReportsFromMember), "t");

        // An everyday service listing is theirs as usual.
        FeedbackResult barber = helper.Submit(transaction, *secrets,
            MakeRequest("out_of_date", "service_listing", listings.serviceListingId), Member(personId), limiters.Get(), 2);
        ASSERT_TRUE(barber.ok) << barber.errorCode;
        EXPECT_EQ(ReportColumn(transaction, db, barber.id, DbSchema::kListingReportsPersonId), StringFromInt(personId));

        // "Your contributions": theirs, with what the page shows about each.
        KeyValueTableArray own = helper.ListOwn(transaction, *secrets, personId);
        ASSERT_EQ(own.size(), 2u);
        for (const KeyValueTable& row : own) {
            if (row.at("id") == StringFromInt(org.id)) {
                EXPECT_EQ(row.at("target_type"), "organization");
                EXPECT_EQ(row.at("target_id"), StringFromInt(listings.organizationId));
                EXPECT_EQ(row.at("target_name"), "Rain City League");
                EXPECT_EQ(row.at("target_path"), "/guide/orgs/rain-city-league");
            } else {
                EXPECT_EQ(row.at("id"), StringFromInt(barber.id));
                EXPECT_EQ(row.at("target_name"), "Corner Barber");
                EXPECT_EQ(row.at("target_path"), "/guide/services");
            }
        }
    });
}

// EV7: a report can be sent about any id, so it mustn't read back the title or
// address of an 18+ event the site isn't showing.
TEST(ReportHelperTest, AReportDoesNotNameAHiddenAdultEvent) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AReportDoesNotNameAHiddenAdultEvent", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t personId = ListingTest::AddPerson(transaction, db, "member@example.com");
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        Limiters limiters;
        ReportHelper helper(db);
        for (int64_t sender : { personId, ownerId }) {
            ASSERT_TRUE(helper.Submit(transaction, *secrets,
                MakeRequest("out_of_date", "event", listings.eventId), Member(sender), limiters.Get(), 0).ok);
        }
        const std::string path = "/events/" + StringFromInt(listings.eventId);
        auto expectNamed = [&](int64_t sender, bool named, const char* when) {
            const KeyValueTable row = helper.ListOwn(transaction, *secrets, sender).at(0);
            EXPECT_EQ(row.at("target_id"), StringFromInt(listings.eventId)) << when;
            EXPECT_EQ(row.at("target_name"), named ? "Board Game Night" : "") << when;
            EXPECT_EQ(row.at("target_path"), named ? path : "") << when;
        };
        expectNamed(personId, true, "not 18+");
        transaction.RunSqlStatement("UPDATE events SET adult = TRUE WHERE id = $1", StringFromInt(listings.eventId));
        expectNamed(personId, false, "18+ itself");
        transaction.RunSqlStatement("UPDATE events SET adult = FALSE WHERE id = $1", StringFromInt(listings.eventId));
        transaction.RunSqlStatement("UPDATE series SET adult = TRUE WHERE id = $1", StringFromInt(listings.seriesId));
        expectNamed(personId, false, "18+ by its series");
        FeedbackTest::AddClaim(transaction, db, ownerId, { ListingTargetType::kSeries, listings.seriesId });
        expectNamed(ownerId, true, "its approved owner");
        secrets->AddSecret(transaction, Secrets::kAdultEventsListed, "true");
        expectNamed(personId, true, "listed");
    });
}

TEST(ReportHelperTest, AnOwnersUpdateNeedsAnApprovedClaim) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AnOwnersUpdateNeedsAnApprovedClaim", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t unconfirmedId = ListingTest::AddPerson(transaction, db, "unconfirmed@example.com");
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com", "Olive", "Owner");
        Limiters limiters;
        ReportHelper helper(db);
        const ListingTarget venue{ ListingTargetType::kVenue, listings.venueId };
        const ListingTarget event{ ListingTargetType::kEvent, listings.eventId };
        const ListingTarget series{ ListingTargetType::kSeries, listings.seriesId };
        const ReportRequest update = MakeRequest("owner_update", "venue", listings.venueId);
        int64_t now = 0;

        EXPECT_EQ(helper.Submit(transaction, *secrets, update, kVisitor, limiters.Get(), ++now).errorCode,
                  kFeedbackErrorSignInRequired);
        EXPECT_EQ(helper.Submit(transaction, *secrets, update, Member(unconfirmedId), limiters.Get(), ++now).errorCode,
                  kFeedbackErrorEmailNotConfirmed);
        EXPECT_EQ(helper.Submit(transaction, *secrets, update, Member(ownerId), limiters.Get(), ++now).errorCode,
                  kFeedbackErrorNotOwner);
        // A pending claim isn't enough.
        FeedbackTest::AddClaim(transaction, db, ownerId, venue, "pending");
        EXPECT_FALSE(helper.IsOwner(transaction, ownerId, venue));
        EXPECT_EQ(helper.Submit(transaction, *secrets, update, Member(ownerId), limiters.Get(), ++now).errorCode,
                  kFeedbackErrorNotOwner);
        EXPECT_EQ(CountReports(transaction), 0);

        transaction.RunSqlStatement("UPDATE listing_claims SET status = 'approved' WHERE person_id = $1",
                                    StringFromInt(ownerId));
        EXPECT_TRUE(helper.IsOwner(transaction, ownerId, venue));
        FeedbackResult sent = helper.Submit(transaction, *secrets, update, Member(ownerId), limiters.Get(), ++now);
        ASSERT_TRUE(sent.ok) << sent.errorCode;
        EXPECT_EQ(ReportColumn(transaction, db, sent.id, DbSchema::kListingReportsFromOwner), "t");

        // A series claim covers its dates; "everything's still right" needs no words.
        EXPECT_FALSE(helper.IsOwner(transaction, ownerId, event));
        FeedbackTest::AddClaim(transaction, db, ownerId, series);
        EXPECT_TRUE(helper.IsOwner(transaction, ownerId, event));
        ReportRequest confirmed = MakeRequest("owner_confirmed", "event", listings.eventId);
        confirmed.message = "";
        FeedbackResult confirmedResult = helper.Submit(transaction, *secrets, confirmed, Member(ownerId), limiters.Get(), ++now);
        ASSERT_TRUE(confirmedResult.ok) << confirmedResult.errorCode;
        EXPECT_EQ(ReportColumn(transaction, db, confirmedResult.id, DbSchema::kListingReportsFromOwner), "t");

        // An ordinary report from an owner is marked as theirs too.
        FeedbackResult ordinary = helper.Submit(transaction, *secrets,
            MakeRequest("new_info", "venue", listings.venueId), Member(ownerId), limiters.Get(), ++now);
        ASSERT_TRUE(ordinary.ok) << ordinary.errorCode;
        EXPECT_EQ(ReportColumn(transaction, db, ordinary.id, DbSchema::kListingReportsFromOwner), "t");
    });
}

TEST(ReportHelperTest, TheLimitsCountOnlyWhatPasses) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheLimitsCountOnlyWhatPasses", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t personId = ListingTest::AddPerson(transaction, db, "member@example.com");
        FeedbackSettingsUpdate update;
        update.signedOutVisitorHourly = 1;
        update.memberHourly = 1;
        ASSERT_TRUE(SaveFeedbackSettings(*secrets, transaction, update).ok);
        Limiters limiters;
        ReportHelper helper(db);
        const ReportRequest request = MakeRequest("new_info", "place", listings.placeId);
        ReportRequest refused = request;
        refused.message = "";

        // A refused form costs nothing.
        EXPECT_EQ(helper.Submit(transaction, *secrets, refused, kVisitor, limiters.Get(), 0).errorCode,
                  kFeedbackErrorRequired);
        EXPECT_TRUE(helper.Submit(transaction, *secrets, request, kVisitor, limiters.Get(), 1).ok);
        EXPECT_EQ(helper.Submit(transaction, *secrets, request, kVisitor, limiters.Get(), 2).errorCode,
                  kFeedbackErrorRateLimited);
        // Another visitor, and a member, each have their own.
        EXPECT_TRUE(helper.Submit(transaction, *secrets, request, { std::nullopt, "198.51.100.7" }, limiters.Get(), 3).ok);
        EXPECT_TRUE(helper.Submit(transaction, *secrets, request, Member(personId), limiters.Get(), 4).ok);
        EXPECT_EQ(helper.Submit(transaction, *secrets, request, Member(personId), limiters.Get(), 5).errorCode,
                  kFeedbackErrorRateLimited);
        // An hour on, the first visitor may send again.
        EXPECT_TRUE(helper.Submit(transaction, *secrets, request, kVisitor, limiters.Get(), 1 + kRateWindowUs).ok);
        EXPECT_EQ(CountReports(transaction), 4);
    });
}

TEST(ReportHelperTest, TheSenderCanChangeTheirsWhileItIsNew) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheSenderCanChangeTheirsWhileItIsNew", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t personId = ListingTest::AddPerson(transaction, db, "member@example.com");
        const int64_t otherId = ListingTest::AddPerson(transaction, db, "other@example.com");
        Limiters limiters;
        ReportHelper helper(db);
        FeedbackResult sent = helper.Submit(transaction, *secrets,
            MakeRequest("closed", "venue", listings.venueId), Member(personId), limiters.Get(), 0);
        ASSERT_TRUE(sent.ok) << sent.errorCode;

        ReportEditRequest edit;
        edit.kind = "moved";
        edit.message = " They moved to Pike Street. ";
        edit.effectiveDateUs = 1790000000000000;
        edit.replyEmail = "member@example.com";
        FeedbackResult changed = helper.UpdateOwn(transaction, *secrets, personId, sent.id, edit);
        ASSERT_TRUE(changed.ok) << changed.errorCode;
        EXPECT_EQ(ReportColumn(transaction, db, sent.id, DbSchema::kListingReportsKind), "moved");
        EXPECT_EQ(ReportColumn(transaction, db, sent.id, DbSchema::kListingReportsMessage), "They moved to Pike Street.");
        EXPECT_EQ(ReportColumn(transaction, db, sent.id, DbSchema::kListingReportsEffectiveDateUs), "1790000000000000");

        // No kind keeps the kind; a date then must still fit it.
        ReportEditRequest keep;
        keep.message = "Pike Street, upstairs.";
        ASSERT_TRUE(helper.UpdateOwn(transaction, *secrets, personId, sent.id, keep).ok);
        EXPECT_EQ(ReportColumn(transaction, db, sent.id, DbSchema::kListingReportsKind), "moved");
        EXPECT_EQ(ReportColumn(transaction, db, sent.id, DbSchema::kListingReportsEffectiveDateUs), "");

        ReportEditRequest toTip = keep;
        toTip.kind = "tip";
        EXPECT_EQ(helper.UpdateOwn(transaction, *secrets, personId, sent.id, toTip).errorCode, kFeedbackErrorBadKind);
        ReportEditRequest toOwner = keep;
        toOwner.kind = "owner_update";
        EXPECT_EQ(helper.UpdateOwn(transaction, *secrets, personId, sent.id, toOwner).errorCode, kFeedbackErrorBadKind);
        ReportEditRequest badEmail = keep;
        badEmail.replyEmail = "nope";
        EXPECT_EQ(helper.UpdateOwn(transaction, *secrets, personId, sent.id, badEmail).errorCode, kFeedbackErrorBadEmail);
        ReportEditRequest badDate = keep;
        badDate.kind = "new_info";
        badDate.effectiveDateUs = 1790000000000000;
        EXPECT_EQ(helper.UpdateOwn(transaction, *secrets, personId, sent.id, badDate).errorCode, kFeedbackErrorBadDate);

        // Someone else's, or none at all, isn't there for them.
        EXPECT_EQ(helper.UpdateOwn(transaction, *secrets, otherId, sent.id, keep).errorCode, kFeedbackErrorNotFound);
        EXPECT_EQ(helper.UpdateOwn(transaction, *secrets, personId, 999999999, keep).errorCode, kFeedbackErrorNotFound);
        // A signed-out report belongs to no one.
        FeedbackResult anonymous = helper.Submit(transaction, *secrets,
            MakeRequest("closed", "venue", listings.venueId), kVisitor, limiters.Get(), 1);
        ASSERT_TRUE(anonymous.ok);
        EXPECT_EQ(helper.UpdateOwn(transaction, *secrets, personId, anonymous.id, keep).errorCode, kFeedbackErrorNotFound);

        // Once decided, it stays as it was.
        ASSERT_TRUE(TableHelpers::ListingReports(db).Decide(transaction, sent.id, "resolved", otherId, "", false));
        EXPECT_EQ(helper.UpdateOwn(transaction, *secrets, personId, sent.id, keep).errorCode, kFeedbackErrorNotEditable);
    });
}

TEST(ReportHelperTest, AnOwnersEditStaysAnOwnersAndNeedsTheClaimStill) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AnOwnersEditStaysAnOwnersAndNeedsTheClaimStill", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        FeedbackTest::AddClaim(transaction, db, ownerId, { ListingTargetType::kOrganization, listings.organizationId });
        Limiters limiters;
        ReportHelper helper(db);
        FeedbackResult sent = helper.Submit(transaction, *secrets,
            MakeRequest("owner_update", "organization", listings.organizationId), Member(ownerId), limiters.Get(), 0);
        ASSERT_TRUE(sent.ok) << sent.errorCode;

        ReportEditRequest confirm;
        confirm.kind = "owner_confirmed";
        ASSERT_TRUE(helper.UpdateOwn(transaction, *secrets, ownerId, sent.id, confirm).ok);
        EXPECT_EQ(ReportColumn(transaction, db, sent.id, DbSchema::kListingReportsKind), "owner_confirmed");
        ReportEditRequest toReport = confirm;
        toReport.kind = "closed";
        toReport.message = "Closed.";
        EXPECT_EQ(helper.UpdateOwn(transaction, *secrets, ownerId, sent.id, toReport).errorCode, kFeedbackErrorBadKind);

        transaction.RunSqlStatement("UPDATE listing_claims SET status = 'revoked' WHERE person_id = $1",
                                    StringFromInt(ownerId));
        EXPECT_EQ(helper.UpdateOwn(transaction, *secrets, ownerId, sent.id, confirm).errorCode, kFeedbackErrorNotOwner);
    });
}

TEST(ReportHelperTest, TheSenderCanWithdrawTheirsWhileItIsNew) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheSenderCanWithdrawTheirsWhileItIsNew", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t personId = ListingTest::AddPerson(transaction, db, "member@example.com");
        const int64_t otherId = ListingTest::AddPerson(transaction, db, "other@example.com");
        Limiters limiters;
        ReportHelper helper(db);
        const ReportRequest request = MakeRequest("new_info", "place", listings.placeId);
        FeedbackResult first = helper.Submit(transaction, *secrets, request, Member(personId), limiters.Get(), 0);
        FeedbackResult second = helper.Submit(transaction, *secrets, request, Member(personId), limiters.Get(), 1);
        ASSERT_TRUE(first.ok && second.ok);

        EXPECT_EQ(helper.DeleteOwn(transaction, otherId, first.id).errorCode, kFeedbackErrorNotFound);
        EXPECT_TRUE(helper.DeleteOwn(transaction, personId, first.id).ok);
        EXPECT_TRUE(TableHelpers::ListingReports(db).GetById(transaction, first.id).empty());
        EXPECT_EQ(helper.DeleteOwn(transaction, personId, first.id).errorCode, kFeedbackErrorNotFound);

        ASSERT_TRUE(TableHelpers::ListingReports(db).Decide(transaction, second.id, "dismissed", otherId, "", false));
        EXPECT_EQ(helper.DeleteOwn(transaction, personId, second.id).errorCode, kFeedbackErrorNotEditable);
        EXPECT_FALSE(TableHelpers::ListingReports(db).GetById(transaction, second.id).empty());
    });
}

}  // namespace
}  // namespace Feedback
