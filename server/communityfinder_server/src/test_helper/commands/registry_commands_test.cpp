#include "commands/registry_commands.h"

#include <string>

#include <gtest/gtest.h>

#include "business_logic/app_seed_test_support.h"
#include "business_logic/registry/registry_test_support.h"
#include "test/src/util/database_test_helper.h"

#include "command_runner.h"

// GD4 1.9 — check_registry and load_registry, run through the registry against
// the test database and the made-up fixture.
namespace TestHelper {
namespace {

int RunCommand(TestHelperContext& ctx, Transaction& transaction, const std::string& name, const Args& args) {
    const CommandInfo* info = ctx.registry.Find(name);
    EXPECT_NE(info, nullptr) << name;
    return info != nullptr ? info->execute(ctx, transaction, args) : -1;
}

std::string Count(Transaction& transaction, const std::string& table) {
    return transaction.RunSqlStatementReturningOneValue("SELECT count(*) FROM " + table);
}

TEST(RegistryCommandsTest, BothAreRegisteredWithTheOthers) {
    CommandRegistry registry;
    RegisterAllCommands(registry);
    for (const char* name : { "check_registry", "load_registry" }) {
        const CommandInfo* command = registry.Find(name);
        ASSERT_NE(command, nullptr) << name;
        EXPECT_EQ(command->name, name);
        ASSERT_EQ(command->flags.size(), 1u);
        EXPECT_EQ(command->flags[0].name, "--folder");
    }
}

TEST(RegistryCommandsTest, LoadFillsTheDatabaseFromItsFolder) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("LoadRegistryCommand", [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        TestHelperContext ctx(testDb.GetDatabaseHelper());
        RegisterRegistryCommands(ctx.registry);
        const Args good{ { "folder", RegistryTest::FixtureFolder("good").string() } };

        EXPECT_EQ(RunCommand(ctx, transaction, "check_registry", good), 0);
        EXPECT_EQ(Count(transaction, "venues"), "0");
        EXPECT_EQ(RunCommand(ctx, transaction, "load_registry", good), 0);
        EXPECT_EQ(Count(transaction, "venues"), "3");
        EXPECT_EQ(Count(transaction, "guide_pages"), "1");
    });
}

// The walkthrough types `--folder=registry_fixture/good`, from whatever folder it
// is in: a relative folder is also looked for beside the program.
TEST(RegistryCommandsTest, ARelativeFolderIsFoundBesideTheProgram) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("RelativeRegistryFolder", [&](Transaction& transaction) {
        TestHelperContext ctx(testDb.GetDatabaseHelper());
        RegisterRegistryCommands(ctx.registry);
        EXPECT_EQ(RunCommand(ctx, transaction, "check_registry", { { "folder", "registry_fixture/good" } }), 0);
        // No folder at all is the real files.
        EXPECT_EQ(RunCommand(ctx, transaction, "check_registry", {}), 0);
    });
}

TEST(RegistryCommandsTest, ABadFolderReturnsOneAndLoadsNothing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("BadRegistryFolder", [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        TestHelperContext ctx(testDb.GetDatabaseHelper());
        RegisterRegistryCommands(ctx.registry);
        for (const std::string& folder :
             { std::string("no/such/folder"), RegistryTest::FixtureFolder("bad").string() }) {
            EXPECT_EQ(RunCommand(ctx, transaction, "check_registry", { { "folder", folder } }), 1) << folder;
            EXPECT_EQ(RunCommand(ctx, transaction, "load_registry", { { "folder", folder } }), 1) << folder;
        }
        EXPECT_EQ(Count(transaction, "venues"), "0");
    });
}

}  // namespace
}  // namespace TestHelper
