#include "adult_event_opt_ins.h"

#include <string>

#include <gtest/gtest.h>

#include "listing_test_support.h"
#include "sql_util/table_helpers/people.h"
#include "test/src/util/database_test_helper.h"
#include "util/types.h"

namespace TableHelpers {
namespace {

std::string CreatedUs(Transaction& transaction, int64_t personId) {
    return transaction.RunSqlStatementReturningOneValue(
        "SELECT created_us FROM adult_event_opt_ins WHERE person_id = $1",
        StringFromInt(personId));
}

TEST(AdultEventOptInsTest, AYesIsOnePersonsRowAndANoDeletesIt) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AYesIsOneRow", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t ada = ListingTest::AddPerson(transaction, databaseHelper, "ada@example.com");
        const int64_t bea = ListingTest::AddPerson(transaction, databaseHelper, "bea@example.com");
        AdultEventOptIns optIns(databaseHelper);
        EXPECT_FALSE(optIns.Has(transaction, ada));
        optIns.Remove(transaction, ada);  // nothing to remove is fine

        optIns.Add(transaction, ada);
        EXPECT_TRUE(optIns.Has(transaction, ada));
        EXPECT_FALSE(optIns.Has(transaction, bea));

        optIns.Add(transaction, bea);
        optIns.Remove(transaction, ada);
        EXPECT_FALSE(optIns.Has(transaction, ada));
        EXPECT_TRUE(optIns.Has(transaction, bea));
    });
}

TEST(AdultEventOptInsTest, ASecondYesChangesNothing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ASecondYes", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t ada = ListingTest::AddPerson(transaction, databaseHelper, "ada@example.com");
        AdultEventOptIns optIns(databaseHelper);
        optIns.Add(transaction, ada);
        transaction.RunSqlStatement("UPDATE adult_event_opt_ins SET created_us = 7");
        optIns.Add(transaction, ada);
        EXPECT_EQ(CreatedUs(transaction, ada), "7");
    });
}

TEST(AdultEventOptInsTest, OneRowPerPerson) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OneRowPerPerson", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t ada = ListingTest::AddPerson(transaction, databaseHelper, "ada@example.com");
        AdultEventOptIns(databaseHelper).Add(transaction, ada);
        EXPECT_THROW(transaction.RunSqlStatement(
                         "INSERT INTO adult_event_opt_ins (person_id) VALUES ($1)",
                         StringFromInt(ada)),
                     std::exception);
    });
}

TEST(AdultEventOptInsTest, DeletingAPersonDeletesTheirRow) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DeletingAPerson", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t ada = ListingTest::AddPerson(transaction, databaseHelper, "ada@example.com");
        AdultEventOptIns optIns(databaseHelper);
        optIns.Add(transaction, ada);
        People(databaseHelper).DeletePerson(transaction, ada);
        EXPECT_FALSE(optIns.Has(transaction, ada));
    });
}

}  // namespace
}  // namespace TableHelpers
