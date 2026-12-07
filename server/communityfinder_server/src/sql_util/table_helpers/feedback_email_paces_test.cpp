#include "feedback_email_paces.h"

#include <string>

#include <gtest/gtest.h>

#include "db_schema/feedback_email_paces.h"
#include "listing_test_support.h"
#include "sql_util/table_helpers/people.h"
#include "test/src/util/database_test_helper.h"
#include "util/types.h"

// CM1 §1.5 and §2.3 — each worker's email pace and stamps.
namespace TableHelpers {
namespace {

std::string Field(const KeyValueTable& row, std::string_view column) {
    return row.at(std::string(column));
}

// A first choice starts from now (no backlog); a second choice changes the
// same row and leaves its stamps alone.
TEST(FeedbackEmailPacesTest, SetPaceCreatesThenUpdatesTheSameRow) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SetPaceCreatesThenUpdatesTheSameRow", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t worker = ListingTest::AddPerson(transaction, databaseHelper, "cass@example.com");
        FeedbackEmailPaces paces(databaseHelper);
        EXPECT_TRUE(paces.GetForPerson(transaction, worker).empty());

        paces.SetPace(transaction, worker, DbSchema::kFeedbackEmailPacesPaceDaily, 5000);
        KeyValueTable first = paces.GetForPerson(transaction, worker);
        ASSERT_FALSE(first.empty());
        EXPECT_EQ(Field(first, DbSchema::kFeedbackEmailPacesPace), "daily");
        EXPECT_EQ(Field(first, DbSchema::kFeedbackEmailPacesToldThroughUs), "5000");
        EXPECT_EQ(Field(first, DbSchema::kFeedbackEmailPacesLastSentUs), "0");

        paces.SetPace(transaction, worker, DbSchema::kFeedbackEmailPacesPaceEveryItem, 9000);
        KeyValueTable second = paces.GetForPerson(transaction, worker);
        EXPECT_EQ(Field(second, DbSchema::kFeedbackEmailPacesId),
                  Field(first, DbSchema::kFeedbackEmailPacesId));
        EXPECT_EQ(Field(second, DbSchema::kFeedbackEmailPacesPace), "every_item");
        EXPECT_EQ(Field(second, DbSchema::kFeedbackEmailPacesToldThroughUs), "5000");
    });
}

// The job meeting a worker for the first time: hourly, from now. A worker who
// already has a row keeps it.
TEST(FeedbackEmailPacesTest, StartFromMakesTheDefaultRowOnce) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("StartFromMakesTheDefaultRowOnce", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t worker = ListingTest::AddPerson(transaction, databaseHelper, "cass@example.com");
        FeedbackEmailPaces paces(databaseHelper);

        KeyValueTable row = paces.StartFrom(transaction, worker, 7000);
        ASSERT_FALSE(row.empty());
        EXPECT_EQ(Field(row, DbSchema::kFeedbackEmailPacesPace), "hourly");
        EXPECT_EQ(Field(row, DbSchema::kFeedbackEmailPacesToldThroughUs), "7000");

        paces.SetPace(transaction, worker, DbSchema::kFeedbackEmailPacesPaceNone, 8000);
        row = paces.StartFrom(transaction, worker, 9000);
        EXPECT_EQ(Field(row, DbSchema::kFeedbackEmailPacesPace), "none");
        EXPECT_EQ(Field(row, DbSchema::kFeedbackEmailPacesToldThroughUs), "7000");
    });
}

TEST(FeedbackEmailPacesTest, TheStampsMoveForward) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheStampsMoveForward", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t worker = ListingTest::AddPerson(transaction, databaseHelper, "cass@example.com");
        FeedbackEmailPaces paces(databaseHelper);
        paces.StartFrom(transaction, worker, 1000);
        transaction.RunSqlStatement(
            "UPDATE feedback_email_paces SET updated_us = 0 WHERE person_id = $1",
            StringFromInt(worker));

        paces.MoveToldThrough(transaction, worker, 2000);
        KeyValueTable row = paces.GetForPerson(transaction, worker);
        EXPECT_EQ(Field(row, DbSchema::kFeedbackEmailPacesToldThroughUs), "2000");
        EXPECT_EQ(Field(row, DbSchema::kFeedbackEmailPacesLastSentUs), "0");
        EXPECT_NE(Field(row, DbSchema::kFeedbackEmailPacesUpdatedUs), "0");

        paces.RecordSent(transaction, worker, 3000, 3500);
        row = paces.GetForPerson(transaction, worker);
        EXPECT_EQ(Field(row, DbSchema::kFeedbackEmailPacesToldThroughUs), "3000");
        EXPECT_EQ(Field(row, DbSchema::kFeedbackEmailPacesLastSentUs), "3500");
    });
}

TEST(FeedbackEmailPacesTest, UnknownPaceIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("UnknownPaceIsRefused", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t worker = ListingTest::AddPerson(transaction, databaseHelper, "cass@example.com");
        EXPECT_THROW(FeedbackEmailPaces(databaseHelper).SetPace(transaction, worker, "weekly", 1000),
                     std::exception);
    });
}

// OneEmailPacePerPerson: a second row for the same person is refused.
TEST(FeedbackEmailPacesTest, OneEmailPacePerPerson) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OneEmailPacePerPerson", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t worker = ListingTest::AddPerson(transaction, databaseHelper, "cass@example.com");
        FeedbackEmailPaces(databaseHelper).StartFrom(transaction, worker, 1000);
        EXPECT_THROW(transaction.RunSqlStatement(
                         "INSERT INTO feedback_email_paces (person_id) VALUES ($1)",
                         StringFromInt(worker)),
                     std::exception);
    });
}

TEST(FeedbackEmailPacesTest, DeletingAPersonDeletesTheirPace) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DeletingAPersonDeletesTheirPace", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t worker = ListingTest::AddPerson(transaction, databaseHelper, "cass@example.com");
        FeedbackEmailPaces paces(databaseHelper);
        paces.StartFrom(transaction, worker, 1000);
        People(databaseHelper).DeletePerson(transaction, worker);
        EXPECT_TRUE(paces.GetForPerson(transaction, worker).empty());
    });
}

}  // namespace
}  // namespace TableHelpers
