#include "command_flags.h"

#include <string>

#include <absl/flags/reflection.h>
#include <gtest/gtest.h>

#include "test/src/util/database_test_helper.h"
#include "util/secrets/secret_keys.h"
#include "util/secrets/secrets_helper.h"

#include "command_runner.h"
#include "commands/utility_commands.h"

// A one-shot run's arguments, from the flags on its command line.
namespace TestHelper {
namespace {

// Sets a flag as "--name=text" does.
void GiveFlag(const std::string& name, const std::string& text) {
    absl::CommandLineFlag* flag = absl::FindCommandLineFlag(name);
    ASSERT_NE(flag, nullptr) << name;
    std::string error;
    ASSERT_TRUE(flag->ParseFrom(text, &error)) << error;
}

TEST(CommandFlagsTest, OnlyTheFlagsGivenBecomeArguments) {
    absl::FlagSaver restore;
    EXPECT_TRUE(ArgsFromFlags().empty());

    GiveFlag("key", "some_key");
    GiveFlag("value", "some value");
    GiveFlag("limit", "5");
    GiveFlag("past", "true");
    GiveFlag("slug", "example-page");
    GiveFlag("folder", "registry_fixture/good");
    EXPECT_EQ(ArgsFromFlags(), (Args{
        { "slug", "example-page" }, { "folder", "registry_fixture/good" },
        { "key", "some_key" }, { "value", "some value" }, { "limit", "5" }, { "past", "true" } }));
}

TEST(CommandFlagsTest, AnEmptyValueIsPassedOnAndClearsASecret) {
    absl::FlagSaver restore;
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("EmptyValueFlag", [&](Transaction& transaction) {
        TestHelperContext ctx(testDb.GetDatabaseHelper());
        ctx.secretsHelper = Secrets::MakeSecretsHelper(ctx.databaseHelper);
        RegisterUtilityCommands(ctx.registry);
        const CommandInfo* setSecret = ctx.registry.Find("set_secret");
        ASSERT_NE(setSecret, nullptr);
        const std::string key(Secrets::kMailSmtpUsername);
        ctx.secretsHelper->AddSecret(transaction, key, "old");

        // Without --value the old one stays.
        GiveFlag("key", key);
        EXPECT_EQ(setSecret->execute(ctx, transaction, ArgsFromFlags()), 1);
        EXPECT_EQ(ctx.secretsHelper->LookupSecret(transaction, key), "old");

        GiveFlag("value", "");
        EXPECT_EQ(setSecret->execute(ctx, transaction, ArgsFromFlags()), 0);
        EXPECT_EQ(ctx.secretsHelper->LookupSecret(transaction, key), "");
    });
}

}  // namespace
}  // namespace TestHelper
