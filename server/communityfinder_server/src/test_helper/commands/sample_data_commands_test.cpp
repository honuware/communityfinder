#include "commands/sample_data_commands.h"

#include <string>

#include <gtest/gtest.h>

#include "business_logic/app_seed_test_support.h"
#include "business_logic/destructive_env_test_support.h"
#include "test/src/util/database_test_helper.h"

#include "command_runner.h"

// PL5 1.2 — populate_sample_data, run through the registry against the test
// database. Its suite is named so *PopulateSampleData* runs it with the tests of
// what it calls.
namespace TestHelper {
namespace {

int RunPopulate(TestHelperContext& ctx, Transaction& transaction) {
    const CommandInfo* info = ctx.registry.Find("populate_sample_data");
    EXPECT_NE(info, nullptr);
    return info != nullptr ? info->execute(ctx, transaction, {}) : -1;
}

int CountRows(Transaction& transaction, const std::string& table) {
    return std::stoi(transaction.RunSqlStatementReturningOneValue("SELECT COUNT(*) FROM " + table));
}

TEST(PopulateSampleDataCommandTest, IsRegisteredWithItsAlias) {
    CommandRegistry registry;
    RegisterSampleDataCommands(registry);
    const CommandInfo* command = registry.Find("populate_sample_data");
    ASSERT_NE(command, nullptr);
    EXPECT_EQ(command->category, "Sample data");
    EXPECT_EQ(registry.Find("psd"), command);
}

TEST(PopulateSampleDataCommandTest, AddsTheSampleEventsOnceAndASecondRunAddsNone) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("PopulateSampleDataCommand", [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        ScopedDestructiveEnv allowed("1");
        TestHelperContext ctx(testDb.GetDatabaseHelper());
        RegisterSampleDataCommands(ctx.registry);
        ASSERT_EQ(CountRows(transaction, "events"), 0);

        ASSERT_EQ(RunPopulate(ctx, transaction), 0);
        const int events = CountRows(transaction, "events");
        EXPECT_GT(events, 0);
        EXPECT_GT(CountRows(transaction, "events WHERE status = 'approved'"), 0);

        ASSERT_EQ(RunPopulate(ctx, transaction), 0);
        EXPECT_EQ(CountRows(transaction, "events"), events);
    });
}

TEST(PopulateSampleDataCommandTest, IsRefusedOutsideAScratchDatabaseUnlessAllowed) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("PopulateSampleDataRefused", [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        ScopedDestructiveEnv notAllowed(nullptr);
        TestHelperContext ctx(testDb.GetDatabaseHelper());
        RegisterSampleDataCommands(ctx.registry);

        EXPECT_EQ(RunPopulate(ctx, transaction), 1);
        EXPECT_EQ(CountRows(transaction, "events"), 0);
    });
}

TEST(PopulateSampleDataCommandTest, AScratchDatabaseIsOneNamedStreamUnderscore) {
    {
        ScopedDestructiveEnv notAllowed(nullptr);
        EXPECT_TRUE(IsSampleDataAllowed("stream_cf_a"));
        EXPECT_FALSE(IsSampleDataAllowed("communityfinder"));
        EXPECT_FALSE(IsSampleDataAllowed("my_stream_cf_a"));
        EXPECT_FALSE(IsSampleDataAllowed("stream"));
        EXPECT_FALSE(IsSampleDataAllowed(""));
    }
    ScopedDestructiveEnv allowed("1");
    EXPECT_TRUE(IsSampleDataAllowed("communityfinder"));
}

}  // namespace
}  // namespace TestHelper
