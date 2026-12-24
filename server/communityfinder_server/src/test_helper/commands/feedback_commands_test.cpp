#include "commands/feedback_commands.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/feedback/claim_helper.h"
#include "business_logic/feedback/feedback_notifications.h"
#include "business_logic/feedback/feedback_queue_helper.h"
#include "business_logic/feedback/feedback_test_support.h"
#include "business_logic/feedback/listing_target.h"
#include "db_schema/listing_reports.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "test/src/util/database_test_helper.h"
#include "util/mail/mail_helper_test_util.h"
#include "util/secrets/secrets_helper.h"
#include "util/types.h"

#include "command_runner.h"

// CM1 §6 — the feedback commands, run through the registry against the test
// database with a hand-built context.
namespace TestHelper {
namespace {

int RunCommand(TestHelperContext& ctx, Transaction& transaction, const std::string& command,
        const Args& args = {}) {
    const CommandInfo* info = ctx.registry.Find(command);
    EXPECT_NE(info, nullptr) << command;
    return info != nullptr ? info->execute(ctx, transaction, args) : -1;
}

std::string Column(const KeyValueTable& row, std::string_view column) {
    auto it = row.find(std::string(column));
    return it != row.end() ? it->second : std::string();
}

// Every report and tip, as a curator of everything sees them.
KeyValueTableArray AllReports(Transaction& transaction, DatabaseHelper databaseHelper) {
    return Feedback::FeedbackQueueHelper(databaseHelper).ListReports(
        transaction, Feedback::FeedbackWorker{ 0, { true, true } }, "", false, 50, 0);
}

// The one report of `kind`.
KeyValueTable ReportOfKind(Transaction& transaction, DatabaseHelper databaseHelper, std::string_view kind) {
    KeyValueTable found;
    int matches = 0;
    for (const KeyValueTable& row : AllReports(transaction, databaseHelper)) {
        if (Column(row, DbSchema::kListingReportsKind) == kind) {
            found = row;
            ++matches;
        }
    }
    EXPECT_EQ(matches, 1) << kind;
    return found;
}

// A context with secrets and the captured mail, the feedback commands registered.
struct Fixture {
    explicit Fixture(DatabaseHelper databaseHelper) : ctx(databaseHelper) {
        ctx.secretsHelper = Secrets::MakeSecretsHelper(databaseHelper);
        mail = ::Mail::Test::MakeTestMailHelper();
        ctx.mailHelper = mail;
        RegisterFeedbackCommands(ctx.registry);
    }
    TestHelperContext ctx;
    ::Mail::Test::TestMailHelperPtr mail;
};

TEST(FeedbackCommandsTest, EachCommandIsRegisteredUnderFeedbackWithItsAlias) {
    CommandRegistry registry;
    RegisterFeedbackCommands(registry);
    for (const auto& [name, alias] : std::map<std::string, std::string>{
             { "create-report", "cr" }, { "list-reports", "lr" }, { "resolve-report", "rr" },
             { "create-claim", "cc" }, { "review-claim", "rc" }, { "set-email-pace", "ep" } }) {
        const CommandInfo* byName = registry.Find(name);
        ASSERT_NE(byName, nullptr) << name;
        EXPECT_EQ(byName->category, "Feedback");
        EXPECT_EQ(registry.Find(alias), byName) << alias;
    }
}

TEST(FeedbackCommandsTest, CreateReportGoesThroughTheSitesChecks) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("CreateReportGoesThroughTheSitesChecks", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Fixture fixture(db);
        TestHelperContext& ctx = fixture.ctx;
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t memberId = FeedbackTest::AddConfirmedPerson(transaction, db, "member@example.com");
        const std::string venue = StringFromInt(listings.venueId);

        ASSERT_EQ(RunCommand(ctx, transaction, "create-report",
                      { { "kind", "closed" }, { "target_type", "venue" }, { "target_id", venue } }), 0);
        ASSERT_EQ(RunCommand(ctx, transaction, "cr",
                      { { "kind", "tip" }, { "message", "A new bookshop on 5th." } }), 0);
        ASSERT_EQ(RunCommand(ctx, transaction, "cr",
                      { { "kind", "out_of_date" }, { "target_type", "organization" },
                        { "target_id", StringFromInt(listings.organizationId) },
                        { "person_id", StringFromInt(memberId) } }), 0);

        // Refused, and nothing more stored.
        for (const Args& bad : std::vector<Args>{
                 { { "target_type", "venue" }, { "target_id", venue } },                  // no kind
                 { { "kind", "closed" } },                                                // a report about nothing
                 { { "kind", "tip" }, { "target_type", "venue" }, { "target_id", venue } },  // a tip about a listing
                 { { "kind", "closed" }, { "target_type", "castle" }, { "target_id", "1" } },
                 { { "kind", "closed" }, { "target_type", "venue" }, { "target_id", "999999" } },
                 { { "kind", "closed" }, { "target_type", "venue" }, { "target_id", venue }, { "person_id", "999999" } },
                 { { "kind", "photo_removal" }, { "target_type", "event" },
                   { "target_id", StringFromInt(listings.eventId) } } }) {
            EXPECT_EQ(RunCommand(ctx, transaction, "create-report", bad), 1);
        }
        ASSERT_EQ(AllReports(transaction, db).size(), 3u);

        // As if sent from the listing's own page, signed out.
        const KeyValueTable closed = ReportOfKind(transaction, db, "closed");
        EXPECT_EQ(Column(closed, DbSchema::kListingReportsPagePath), "/guide/venues/by-id/" + venue);
        EXPECT_EQ(Column(closed, DbSchema::kListingReportsMessage), "Sent from the test helper.");
        EXPECT_EQ(Column(closed, DbSchema::kListingReportsFromMember), "f");
        EXPECT_EQ(Column(closed, "target_name"), "The Cuff");

        const KeyValueTable tip = ReportOfKind(transaction, db, "tip");
        EXPECT_EQ(Column(tip, DbSchema::kListingReportsPagePath), "/tips");
        EXPECT_EQ(Column(tip, DbSchema::kListingReportsMessage), "A new bookshop on 5th.");

        const KeyValueTable fromMember = ReportOfKind(transaction, db, "out_of_date");
        EXPECT_EQ(Column(fromMember, DbSchema::kListingReportsFromMember), "t");
        EXPECT_EQ(Column(fromMember, DbSchema::kListingReportsPersonId), StringFromInt(memberId));
    });
}

TEST(FeedbackCommandsTest, AnOwnersUpdateNeedsAnApprovedClaim) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AnOwnersUpdateNeedsAnApprovedClaim", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Fixture fixture(db);
        TestHelperContext& ctx = fixture.ctx;
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        const Args update{ { "kind", "owner_update" }, { "target_type", "series" },
                           { "target_id", StringFromInt(listings.seriesId) },
                           { "message", "We meet on Fridays now." }, { "person_id", StringFromInt(ownerId) } };

        EXPECT_EQ(RunCommand(ctx, transaction, "create-report", update), 1);
        FeedbackTest::AddClaim(transaction, db, ownerId,
                               *Feedback::ParseTarget("series", listings.seriesId));
        ASSERT_EQ(RunCommand(ctx, transaction, "create-report", update), 0);
        // "Everything's still right" needs no words.
        ASSERT_EQ(RunCommand(ctx, transaction, "create-report",
                      { { "kind", "owner_confirmed" }, { "target_type", "series" },
                        { "target_id", StringFromInt(listings.seriesId) },
                        { "person_id", StringFromInt(ownerId) } }), 0);

        EXPECT_EQ(Column(ReportOfKind(transaction, db, "owner_update"), DbSchema::kListingReportsFromOwner), "t");
        const KeyValueTable confirmed = ReportOfKind(transaction, db, "owner_confirmed");
        EXPECT_EQ(Column(confirmed, DbSchema::kListingReportsFromOwner), "t");
        EXPECT_EQ(Column(confirmed, DbSchema::kListingReportsMessage), "");
    });
}

TEST(FeedbackCommandsTest, ListReportsFiltersByStatus) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ListReportsFiltersByStatus", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Fixture fixture(db);
        TestHelperContext& ctx = fixture.ctx;
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const std::string venue = StringFromInt(listings.venueId);
        ASSERT_EQ(RunCommand(ctx, transaction, "cr",
                      { { "kind", "closed" }, { "target_type", "venue" }, { "target_id", venue } }), 0);
        ASSERT_EQ(RunCommand(ctx, transaction, "cr",
                      { { "kind", "moved" }, { "target_type", "venue" }, { "target_id", venue } }), 0);
        ctx.currentPersonId = FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com");
        ASSERT_EQ(RunCommand(ctx, transaction, "rr",
                      { { "id", Column(ReportOfKind(transaction, db, "closed"), DbSchema::kListingReportsId) } }), 0);

        testing::internal::CaptureStdout();
        const int listedNew = RunCommand(ctx, transaction, "list-reports", { { "status", "new" } });
        const std::string newOnes = testing::internal::GetCapturedStdout();
        EXPECT_EQ(listedNew, 0);
        EXPECT_NE(newOnes.find("moved"), std::string::npos);
        EXPECT_EQ(newOnes.find("closed"), std::string::npos);
        EXPECT_NE(newOnes.find("1 item(s), newest first."), std::string::npos);

        testing::internal::CaptureStdout();
        const int listedAll = RunCommand(ctx, transaction, "lr");
        const std::string all = testing::internal::GetCapturedStdout();
        EXPECT_EQ(listedAll, 0);
        EXPECT_NE(all.find("closed"), std::string::npos);
        EXPECT_NE(all.find("2 item(s), newest first."), std::string::npos);

        EXPECT_EQ(RunCommand(ctx, transaction, "lr", { { "status", "pending" } }), 1);
    });
}

TEST(FeedbackCommandsTest, ResolveReportStampsTellsAndDecidesOnce) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ResolveReportStampsTellsAndDecidesOnce", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Fixture fixture(db);
        TestHelperContext& ctx = fixture.ctx;
        FeedbackTest::SetSiteAddress(transaction, *ctx.secretsHelper);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const std::string venue = StringFromInt(listings.venueId);
        ASSERT_EQ(RunCommand(ctx, transaction, "cr",
                      { { "kind", "closed" }, { "target_type", "venue" }, { "target_id", venue },
                        { "reply_email", "pat@example.com" } }), 0);
        ASSERT_EQ(RunCommand(ctx, transaction, "cr",
                      { { "kind", "moved" }, { "target_type", "venue" }, { "target_id", venue } }), 0);
        const std::string closedId = Column(ReportOfKind(transaction, db, "closed"), DbSchema::kListingReportsId);
        const std::string movedId = Column(ReportOfKind(transaction, db, "moved"), DbSchema::kListingReportsId);
        const Args resolve{ { "id", closedId }, { "verify", "true" }, { "notify", "true" },
                            { "notes", "Called them; it closed in July." } };

        // A decision records who made it.
        EXPECT_EQ(RunCommand(ctx, transaction, "resolve-report", resolve), 1);
        const int64_t curatorId = FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com");
        ctx.currentPersonId = curatorId;
        EXPECT_EQ(RunCommand(ctx, transaction, "resolve-report", { { "id", "x" } }), 1);
        EXPECT_EQ(RunCommand(ctx, transaction, "resolve-report",
                      { { "id", movedId }, { "dismiss", "true" }, { "verify", "true" } }), 1);

        ASSERT_EQ(RunCommand(ctx, transaction, "resolve-report", resolve), 0);
        const KeyValueTable closed = ReportOfKind(transaction, db, "closed");
        EXPECT_EQ(Column(closed, DbSchema::kListingReportsStatus), "resolved");
        EXPECT_EQ(Column(closed, DbSchema::kListingReportsVerifiedStamped), "t");
        EXPECT_EQ(Column(closed, DbSchema::kListingReportsReviewedByPersonId), StringFromInt(curatorId));
        EXPECT_EQ(Column(closed, DbSchema::kListingReportsReviewNotes), "Called them; it closed in July.");
        ASSERT_EQ(fixture.mail->GetMessages().size(), 1u);
        EXPECT_EQ(fixture.mail->GetMessages()[0].GetTo()[0].address, "pat@example.com");

        // Once decided, it stays decided.
        EXPECT_EQ(RunCommand(ctx, transaction, "rr", { { "id", closedId } }), 1);

        ASSERT_EQ(RunCommand(ctx, transaction, "rr", { { "id", movedId }, { "dismiss", "true" } }), 0);
        EXPECT_EQ(Column(ReportOfKind(transaction, db, "moved"), DbSchema::kListingReportsStatus), "dismissed");
        EXPECT_EQ(fixture.mail->GetMessages().size(), 1u);
    });
}

TEST(FeedbackCommandsTest, ClaimsAreMadeAndReviewedThroughTheHelpers) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ClaimsAreMadeAndReviewedThroughTheHelpers", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Fixture fixture(db);
        TestHelperContext& ctx = fixture.ctx;
        FeedbackTest::SetSiteAddress(transaction, *ctx.secretsHelper);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com", "Olive", "Owner");
        const int64_t unconfirmedId = ListingTest::AddPerson(transaction, db, "new@example.com");
        const Args claim{ { "person_id", StringFromInt(ownerId) }, { "target_type", "venue" },
                          { "target_id", StringFromInt(listings.venueId) },
                          { "how_to_verify", "Call the bar." } };

        ASSERT_EQ(RunCommand(ctx, transaction, "create-claim", claim), 0);
        for (const Args& bad : std::vector<Args>{
                 claim,  // already claimed
                 { { "person_id", StringFromInt(ownerId) }, { "target_type", "event" },
                   { "target_id", StringFromInt(listings.eventId) } },  // can't be claimed
                 { { "person_id", StringFromInt(unconfirmedId) }, { "target_type", "venue" },
                   { "target_id", StringFromInt(listings.venueId) } },  // email not confirmed
                 { { "target_type", "venue" }, { "target_id", StringFromInt(listings.venueId) } },
                 { { "person_id", StringFromInt(ownerId) }, { "target_type", "series" },
                   { "target_id", StringFromInt(listings.seriesId) }, { "relationship", "landlord" } } }) {
            EXPECT_EQ(RunCommand(ctx, transaction, "cc", bad), 1);
        }
        Feedback::ClaimHelper claims(db);
        KeyValueTableArray own = claims.ListOwn(transaction, *Secrets::MakeSecretsHelper(db), ownerId);
        ASSERT_EQ(own.size(), 1u);
        const std::string claimId = Column(own[0], "id");
        EXPECT_EQ(Column(own[0], "relationship"), "owner");
        EXPECT_EQ(Column(own[0], "how_to_verify"), "Call the bar.");

        const Args approve{ { "id", claimId }, { "decision", "approve" }, { "notes", "Olive answered." } };
        EXPECT_EQ(RunCommand(ctx, transaction, "review-claim", approve), 1);  // no login
        ctx.currentPersonId = FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com");
        EXPECT_EQ(RunCommand(ctx, transaction, "rc", { { "id", claimId }, { "decision", "bless" } }), 1);
        ASSERT_EQ(RunCommand(ctx, transaction, "rc", approve), 0);
        EXPECT_EQ(Column(claims.ListOwn(transaction, *Secrets::MakeSecretsHelper(db), ownerId)[0], "status"), "approved");
        ASSERT_EQ(fixture.mail->GetMessages().size(), 1u);
        EXPECT_EQ(fixture.mail->GetMessages()[0].GetTo()[0].address, "owner@example.com");

        ASSERT_EQ(RunCommand(ctx, transaction, "rc", { { "id", claimId }, { "decision", "revoke" } }), 0);
        EXPECT_EQ(Column(claims.ListOwn(transaction, *Secrets::MakeSecretsHelper(db), ownerId)[0], "status"), "revoked");
    });
}

TEST(FeedbackCommandsTest, SetEmailPaceForAPersonOrWhoeverIsLoggedIn) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SetEmailPaceForAPersonOrWhoeverIsLoggedIn", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Fixture fixture(db);
        TestHelperContext& ctx = fixture.ctx;
        const int64_t curatorId = FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com");
        const int64_t otherId = FeedbackTest::AddConfirmedPerson(transaction, db, "other@example.com");
        Feedback::FeedbackNotifications notifications(db);

        ASSERT_EQ(RunCommand(ctx, transaction, "set-email-pace",
                      { { "person_id", StringFromInt(curatorId) }, { "pace", "daily" } }), 0);
        EXPECT_EQ(notifications.GetEmailPace(transaction, curatorId), "daily");

        for (const Args& bad : std::vector<Args>{
                 { { "person_id", StringFromInt(curatorId) }, { "pace", "weekly" } },
                 { { "person_id", StringFromInt(curatorId) } },
                 { { "person_id", "999999" }, { "pace", "none" } },
                 { { "pace", "none" } } }) {  // nobody logged in
            EXPECT_EQ(RunCommand(ctx, transaction, "ep", bad), 1);
        }
        EXPECT_EQ(notifications.GetEmailPace(transaction, curatorId), "daily");

        ctx.currentPersonId = otherId;
        ASSERT_EQ(RunCommand(ctx, transaction, "ep", { { "pace", "every_item" } }), 0);
        EXPECT_EQ(notifications.GetEmailPace(transaction, otherId), "every_item");
    });
}

}  // namespace
}  // namespace TestHelper
