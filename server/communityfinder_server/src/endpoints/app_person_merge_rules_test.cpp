#include "app_person_merge_rules.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "business_logic/app_service_account_config.h"
#include "business_logic/create_app_tables.h"
#include "business_logic/feedback/feedback_test_support.h"
#include "business_logic/feedback/listing_target.h"
#include "business_logic/person_merge/person_merge_helper.h"
#include "db_schema/feedback_email_paces.h"
#include "db_schema/listing_claims.h"
#include "db_schema/listing_reports.h"
#include "endpoints/endpoint_auth_helper.h"
#include "endpoints/endpoint_test_helper.h"
#include "endpoints/register_app_services.h"
#include "endpoints/web_app.h"
#include "sql_util/table_helpers/listing_claims.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "sql_util/table_helpers/people.h"
#include "test/src/util/database_test_helper.h"
#include "util/types.h"

namespace Endpoints {
namespace {

using PersonMerge::MergeProblem;
using PersonMerge::MergeResult;
using PersonMerge::PersonColumn;
using PersonMerge::PersonMergeHelper;
using PersonMerge::PersonMergeRules;

// The rules the app registers, added to the framework's, as the endpoint builds
// them.
PersonMergeRules AppRules() {
    PersonMergeRules rules = PersonMergeRules::Framework();
    rules.Add(MakeAppPersonMergeRules().rules);
    return rules;
}

// ---- Every person column the app has, and why a merge treats it right -------

// "table.column" and the reason. A foreign key to people is moved to the kept
// account by the merge (or handled by the table's rule). A plain id isn't seen
// by the merge, so its reason says what makes that right.
const std::map<std::string, std::string>& ReviewedPersonColumns() {
    static const std::map<std::string, std::string> columns = {
        // Foreign keys.
        { "listing_claims.person_id",
          "Has a rule: the claims move, and one pending and one approved claim per listing are kept." },
        { "listing_reports.person_id",
          "The default: the reports and tips they sent move, with nothing unique about them." },
        { "feedback_email_paces.person_id",
          "The default: one row per worker, so the kept account's own choice stays, and the "
          "duplicate's moves only when it has none." },
        { "adult_event_opt_ins.person_id",
          "The default: one row per member, so the kept account's own choice stays, and the "
          "duplicate's moves only when it has none." },
        // Plain ids that say whose something is: read through person_merges.
        { "event_submissions.submitted_by_person_id",
          "Not moved, but every read follows person_merges (kSqlAccountsHeldByPerson, "
          "EventSubmissions::GetSubmitter), so the kept account has the submissions." },
        // Plain ids that say who did something. Nobody's access, list or email
        // depends on them, and the account merged away keeps its row and name,
        // so the record of who acted stays true.
        { "events.created_by_person_id", "Who entered the event: a record, never read as an owner." },
        { "events.reviewed_by_person_id", "Which curator decided the event: a record." },
        { "event_gallery_photos.consent_confirmed_by_person_id", "Who confirmed consent: a record." },
        { "listing_claims.reviewed_by_person_id", "Which curator decided the claim: a record." },
        { "listing_reports.reviewed_by_person_id", "Which curator closed the report: a record." },
    };
    return columns;
}

// Every column of the app's tables that points at a person: by a foreign key,
// or by its name for the plain ids.
std::set<std::string> PersonColumnsInTheDatabase(
    Transaction& transaction, const PersonMergeHelper& helper) {
    std::set<std::string> appTables;
    for (std::string_view table : AppTableCreationOrder()) {
        appTables.insert(std::string(table));
    }
    std::set<std::string> found;
    for (const PersonColumn& column : helper.ListPersonColumns(transaction)) {
        if (appTables.count(column.tableName)) {
            found.insert(column.tableName + "." + column.columnName);
        }
    }
    const KeyValueTableArray named = transaction.RunSqlStatementReturningKeyValueTableArray(
        "SELECT table_name, column_name FROM information_schema.columns "
        "WHERE table_schema = current_schema() AND column_name LIKE '%person_id'");
    for (const KeyValueTable& row : named) {
        if (appTables.count(row.at("table_name"))) {
            found.insert(row.at("table_name") + "." + row.at("column_name"));
        }
    }
    return found;
}

// Fails the day a person column is added to an app table and nobody has said
// what a merge does with it, and on an entry left behind for a column that went.
TEST(AppPersonMergeRulesTest, EveryPersonColumnTheAppHasIsReviewed) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AppMergeReviewed", [&](Transaction& transaction) {
        PersonMergeHelper helper(testDb.GetDatabaseHelper(), AppRules());
        std::set<std::string> reviewed;
        for (const auto& [column, reason] : ReviewedPersonColumns()) {
            EXPECT_FALSE(reason.empty()) << column;
            reviewed.insert(column);
        }
        EXPECT_THAT(PersonColumnsInTheDatabase(transaction, helper),
                    ::testing::ContainerEq(reviewed));
    });
}

// The control for the test above: a table's new person column is found whether
// or not it is a foreign key.
TEST(AppPersonMergeRulesTest, ANewPersonColumnIsNoticed) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AppMergeNewColumn", [&](Transaction& transaction) {
        transaction.RunSqlStatement(
            "ALTER TABLE venues ADD COLUMN added_by_person_id bigint, "
            "ADD COLUMN host bigint REFERENCES people(id)");
        PersonMergeHelper helper(testDb.GetDatabaseHelper(), AppRules());
        const std::set<std::string> found = PersonColumnsInTheDatabase(transaction, helper);
        EXPECT_TRUE(found.count("venues.added_by_person_id"));
        EXPECT_TRUE(found.count("venues.host"));
    });
}

// The merge refuses everything while any table needs a rule and has none, so
// this also covers the framework's tables in this app's database. The test
// harness doesn't make the claims' conditional indexes, so each test that needs
// them makes them first.
TEST(AppPersonMergeRulesTest, TheMergeCanHandleEveryTable) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AppMergeCoverage", [&](Transaction& transaction) {
        DbSchema::CreateListingClaimsIndexes(transaction);
        PersonMergeHelper helper(testDb.GetDatabaseHelper(), AppRules());
        for (const PersonColumn& column : helper.ListPersonColumns(transaction)) {
            EXPECT_TRUE(column.Covered())
                << column.tableName << "." << column.columnName << ": " << column.problem;
        }
        EXPECT_THAT(helper.ListRulesWithoutATable(transaction), ::testing::IsEmpty());
    });
}

TEST(AppPersonMergeRulesTest, WithoutTheAppsRulesTheClaimsStopEveryMerge) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AppMergeNoRules", [&](Transaction& transaction) {
        DbSchema::CreateListingClaimsIndexes(transaction);
        PersonMergeHelper helper(testDb.GetDatabaseHelper(), PersonMergeRules::Framework());
        std::set<std::string> uncovered;
        for (const PersonColumn& column : helper.ListPersonColumns(transaction)) {
            if (!column.Covered()) {
                uncovered.insert(column.tableName);
            }
        }
        EXPECT_THAT(uncovered,
                    ::testing::ElementsAre(std::string(DbSchema::kListingClaimsTable)));
    });
}

// ---- A merge of two members --------------------------------------------------

struct TwoAccounts {
    int64_t kept = 0;
    int64_t duplicate = 0;
};

TwoAccounts AddTwoAccounts(Transaction& transaction, DatabaseHelper databaseHelper) {
    TableHelpers::People people(databaseHelper);
    return { people.AddPerson(transaction, "keep@example.com", "Kay", "Keeper", "h"),
             people.AddPerson(transaction, "dupe@example.com", "Dee", "Dupe", "h") };
}

int64_t CountFor(Transaction& transaction, std::string_view table, int64_t personId) {
    return std::stoll(transaction.RunSqlStatementReturningOneValue(
        "SELECT count(*) FROM " + std::string(table) + " WHERE person_id = $1::bigint",
        StringFromInt(personId)));
}

TEST(AppPersonMergeRulesTest, ClaimsMoveAndOneInEachLiveStatusPerListingIsKept) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AppMergeClaims", [&](Transaction& transaction) {
        DbSchema::CreateListingClaimsIndexes(transaction);
        DatabaseHelper db = testDb.GetDatabaseHelper();
        const TwoAccounts accounts = AddTwoAccounts(transaction, db);
        const ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const Feedback::ListingTarget organization{
            TableHelpers::ListingTargetType::kOrganization, listings.organizationId };
        const Feedback::ListingTarget venue{
            TableHelpers::ListingTargetType::kVenue, listings.venueId };
        // Both claimed the organization; only the duplicate claimed the venue,
        // and it was turned down there once before.
        const int64_t keptClaim =
            FeedbackTest::AddClaim(transaction, db, accounts.kept, organization, "approved");
        const int64_t sameClaim =
            FeedbackTest::AddClaim(transaction, db, accounts.duplicate, organization, "approved");
        const int64_t venueClaim =
            FeedbackTest::AddClaim(transaction, db, accounts.duplicate, venue, "approved");
        const int64_t oldClaim =
            FeedbackTest::AddClaim(transaction, db, accounts.duplicate, organization, "rejected");

        const MergeResult result = PersonMergeHelper(db, AppRules())
            .Merge(transaction, accounts.kept, accounts.duplicate, std::nullopt);

        ASSERT_TRUE(result.Ok()) << result.message;
        TableHelpers::ListingClaims claims(db);
        EXPECT_FALSE(claims.GetById(transaction, keptClaim).empty());
        EXPECT_TRUE(claims.GetById(transaction, sameClaim).empty());
        for (int64_t moved : { venueClaim, oldClaim }) {
            const KeyValueTable row = claims.GetById(transaction, moved);
            ASSERT_FALSE(row.empty()) << moved;
            EXPECT_EQ(row.at(std::string(DbSchema::kListingClaimsPersonId)),
                      StringFromInt(accounts.kept));
        }
        EXPECT_EQ(CountFor(transaction, DbSchema::kListingClaimsTable, accounts.duplicate), 0);
    });
}

// A pending claim and an approved one on the same listing are both kept, on
// whichever account each was: dropping the approved one would stop the person
// being that listing's owner, and lose who approved it.
TEST(AppPersonMergeRulesTest, AnApprovedClaimSurvivesAPendingOneOnTheOtherAccount) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AppMergeApprovedClaim", [&](Transaction& transaction) {
        DbSchema::CreateListingClaimsIndexes(transaction);
        DatabaseHelper db = testDb.GetDatabaseHelper();
        const TwoAccounts accounts = AddTwoAccounts(transaction, db);
        const ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const Feedback::ListingTarget venue{
            TableHelpers::ListingTargetType::kVenue, listings.venueId };
        const Feedback::ListingTarget organization{
            TableHelpers::ListingTargetType::kOrganization, listings.organizationId };
        TableHelpers::ListingClaims claims(db);
        FeedbackTest::AddClaim(transaction, db, accounts.kept, venue, "pending");
        const int64_t approved =
            FeedbackTest::AddClaim(transaction, db, accounts.duplicate, venue, "pending");
        ASSERT_TRUE(claims.Decide(
            transaction, approved, "pending", "approved", accounts.kept, "Called the bar."));
        FeedbackTest::AddClaim(transaction, db, accounts.kept, organization, "approved");
        FeedbackTest::AddClaim(transaction, db, accounts.duplicate, organization, "pending");

        const MergeResult result = PersonMergeHelper(db, AppRules())
            .Merge(transaction, accounts.kept, accounts.duplicate, std::nullopt);

        ASSERT_TRUE(result.Ok()) << result.message;
        EXPECT_EQ(result.TotalDroppedAsDuplicate(), 0);
        EXPECT_TRUE(claims.HasApprovedClaim(transaction, accounts.kept, venue));
        EXPECT_TRUE(claims.HasApprovedClaim(transaction, accounts.kept, organization));
        const KeyValueTable row = claims.GetById(transaction, approved);
        ASSERT_FALSE(row.empty());
        EXPECT_EQ(row.at(std::string(DbSchema::kListingClaimsReviewedByPersonId)),
                  StringFromInt(accounts.kept));
        EXPECT_FALSE(row.at(std::string(DbSchema::kListingClaimsReviewedUs)).empty());
        EXPECT_EQ(row.at(std::string(DbSchema::kListingClaimsReviewNotes)), "Called the bar.");
        EXPECT_EQ(CountFor(transaction, DbSchema::kListingClaimsTable, accounts.kept), 4);
    });
}

TEST(AppPersonMergeRulesTest, ReportsMoveAndTheKeptAccountsEmailPaceStays) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AppMergeReports", [&](Transaction& transaction) {
        DbSchema::CreateListingClaimsIndexes(transaction);
        DatabaseHelper db = testDb.GetDatabaseHelper();
        const TwoAccounts accounts = AddTwoAccounts(transaction, db);
        KeyValueTable report = ListingTest::MakeReport("tip", "", 0);
        report[std::string(DbSchema::kListingReportsPersonId)] = StringFromInt(accounts.duplicate);
        TableHelpers::ListingReports(db).Insert(transaction, report);
        transaction.RunSqlStatement(
            "INSERT INTO feedback_email_paces (person_id, pace) "
            "VALUES ($1::bigint, 'daily'), ($2::bigint, 'none')",
            StringFromInt(accounts.kept), StringFromInt(accounts.duplicate));

        const MergeResult result = PersonMergeHelper(db, AppRules())
            .Merge(transaction, accounts.kept, accounts.duplicate, std::nullopt);

        ASSERT_TRUE(result.Ok()) << result.message;
        EXPECT_EQ(CountFor(transaction, DbSchema::kListingReportsTable, accounts.kept), 1);
        EXPECT_EQ(CountFor(transaction, DbSchema::kFeedbackEmailPacesTable, accounts.duplicate), 0);
        EXPECT_EQ(transaction.RunSqlStatementReturningOneValue(
                      "SELECT pace FROM feedback_email_paces WHERE person_id = $1::bigint",
                      StringFromInt(accounts.kept)),
                  "daily");
    });
}

TEST(AppPersonMergeRulesTest, TheSchedulersAccountIsRefusedOnEitherSide) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AppMergeScheduler", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        TableHelpers::People people(db);
        const int64_t member = people.AddPerson(transaction, "keep@example.com", "Kay", "Keeper", "h");
        const int64_t scheduler = people.AddPerson(
            transaction, std::string(App::kSchedulerServiceAccountEmail), "Sched", "Uler", "h");
        PersonMergeHelper helper(db, AppRules());
        EXPECT_EQ(helper.Merge(transaction, member, scheduler, std::nullopt).problem,
                  MergeProblem::SystemAccount);
        EXPECT_EQ(helper.Merge(transaction, scheduler, member, std::nullopt).problem,
                  MergeProblem::SystemAccount);
    });
}

// What the server runs with: RegisterAppServices puts the rules where
// honuware's endpoint looks for them.
TEST(AppPersonMergeRulesTest, TheServerRegistersTheRules) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AppMergeRegistered", [&](Transaction& transaction) {
        EndpointTestHelper endpointHelper(transaction, testDb);
        RegisterAppServices(endpointHelper.GetWebApp());
        auto service = endpointHelper.GetWebApp().GetService<PersonMergeRulesService>();
        ASSERT_NE(service, nullptr);
        EXPECT_TRUE(service->rules.HasRule(DbSchema::kListingClaimsTable));
        EXPECT_EQ(service->rules.RefusedEmailDomain(), App::kServiceAccountEmailDomain);
        EXPECT_TRUE(service->rules.RefusesTheSignedInAccountAsDuplicate());
    });
}

}  // namespace
}  // namespace Endpoints
