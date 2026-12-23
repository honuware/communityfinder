#include "commands/utility_commands.h"

#include <string>

#include <gtest/gtest.h>

#include "test/src/util/database_test_helper.h"
#include "util/secrets/secret_keys.h"
#include "util/secrets/secrets_helper.h"

#include "command_runner.h"

// The utility commands, run through the registry against the test database.
namespace TestHelper {
namespace {

int RunSetSecret(TestHelperContext& ctx, Transaction& transaction, const Args& args) {
    const CommandInfo* info = ctx.registry.Find("set_secret");
    EXPECT_NE(info, nullptr);
    return info != nullptr ? info->execute(ctx, transaction, args) : -1;
}

TEST(UtilityCommandsTest, SetSecretStoresTheValueAndReplacesTheOldOne) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SetSecret", [&](Transaction& transaction) {
        TestHelperContext ctx(testDb.GetDatabaseHelper());
        ctx.secretsHelper = Secrets::MakeSecretsHelper(ctx.databaseHelper);
        RegisterUtilityCommands(ctx.registry);
        const std::string key(Secrets::kMailServerName);

        ASSERT_EQ(RunSetSecret(ctx, transaction, { { "key", key }, { "value", "first" } }), 0);
        EXPECT_EQ(ctx.secretsHelper->LookupSecret(transaction, key), "first");
        ASSERT_EQ(RunSetSecret(ctx, transaction, { { "key", key }, { "value", "second" } }), 0);
        EXPECT_EQ(ctx.secretsHelper->LookupSecret(transaction, key), "second");
    });
}

TEST(UtilityCommandsTest, SetSecretNeedsBothAKeyAndAValue) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SetSecretMissing", [&](Transaction& transaction) {
        TestHelperContext ctx(testDb.GetDatabaseHelper());
        ctx.secretsHelper = Secrets::MakeSecretsHelper(ctx.databaseHelper);
        RegisterUtilityCommands(ctx.registry);
        const std::string key(Secrets::kMailServerName);
        ASSERT_EQ(RunSetSecret(ctx, transaction, { { "key", key }, { "value", "kept" } }), 0);

        EXPECT_EQ(RunSetSecret(ctx, transaction, { { "key", key } }), 1);
        EXPECT_EQ(RunSetSecret(ctx, transaction, { { "value", "lost" } }), 1);
        EXPECT_EQ(ctx.secretsHelper->LookupSecret(transaction, key), "kept");
    });
}

}  // namespace
}  // namespace TestHelper
