#include "command_runner.h"

#include <string>

#include <gtest/gtest.h>

#include "business_logic/app_seed_test_support.h"
#include "business_logic/destructive_env_test_support.h"
#include "test/src/util/database_test_helper.h"
#include "test/src/util/test_transaction_provider.h"
#include "util/secrets/secret_keys.h"

// The context main.cpp makes, on a database seeded as a new one is.
namespace TestHelper {
namespace {

std::string CountEvents(Transaction& transaction) {
    return transaction.RunSqlStatementReturningOneValue("SELECT COUNT(*) FROM events");
}

// Real email is the default, and a new database has no mail password.
TEST(CommandRunnerTest, WithNoMailPasswordOnlyTheCommandsThatSendMailFail) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("NoMailPassword", [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        ScopedDestructiveEnv allowed("1");
        const std::string key(Secrets::kMailAppPassword);
        Secrets::MakeSecretsHelper(testDb.GetDatabaseHelper())->AddSecret(transaction, key, "");

        auto ctx = CreateContext(testDb.GetDatabaseHelper(), MakeTestTransactionProvider(transaction),
                                 /*sendRealEmail=*/true);
        ASSERT_EQ(ExecuteCommand(*ctx, "populate_sample_data", {}), 0);
        EXPECT_NE(CountEvents(transaction), "0");

        const Args job = { { "name", "archive_past_events" } };
        EXPECT_EQ(ExecuteCommand(*ctx, "run-job", job), 1);
        // Setting the password is enough: the same context can then send.
        ASSERT_EQ(ExecuteCommand(*ctx, "set_secret", { { "key", key }, { "value", "x" } }), 0);
        EXPECT_EQ(ctx->secretsHelper->LookupSecret(transaction, key), "x");
        EXPECT_EQ(ExecuteCommand(*ctx, "run-job", job), 0);
    });
}

TEST(CommandRunnerTest, CapturedMailIsTheContextsOwnAndNeedsNoPassword) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("CapturedMail", [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        Secrets::MakeSecretsHelper(testDb.GetDatabaseHelper())
            ->AddSecret(transaction, Secrets::kMailAppPassword, "");

        auto ctx = CreateContext(testDb.GetDatabaseHelper(), MakeTestTransactionProvider(transaction),
                                 /*sendRealEmail=*/false);
        ASSERT_NE(ctx->mailHelper, nullptr);
        EXPECT_EQ(MailFor(*ctx, transaction), ctx->mailHelper);
    });
}

}  // namespace
}  // namespace TestHelper
