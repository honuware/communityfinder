#include "business_logic/registry/registry_command.h"

#include <filesystem>
#include <sstream>
#include <string>
#include <system_error>

#include <gtest/gtest.h>

#include "business_logic/app_seed_test_support.h"
#include "business_logic/populate_sample_data.h"
#include "business_logic/registry/registry_test_support.h"
#include "test/src/util/database_test_helper.h"

namespace Registry {
namespace {

std::string Good() { return RegistryTest::FixtureFolder("good").string(); }

// Runs what follows from this folder, and goes back when it's done.
class InFolder {
public:
    explicit InFolder(const std::filesystem::path& folder)
        : before_(std::filesystem::current_path()) {
        std::filesystem::current_path(folder);
    }
    ~InFolder() {
        std::error_code ignored;
        std::filesystem::current_path(before_, ignored);
    }
    InFolder(const InFolder&) = delete;
    InFolder& operator=(const InFolder&) = delete;

private:
    std::filesystem::path before_;
};

TEST(RegistryCommandTest, CheckSaysWhatTheGoodFilesHold) {
    std::ostringstream output;
    EXPECT_EQ(CheckRegistryCommand(Good(), output), 0);
    EXPECT_EQ(output.str(),
              "Registry files are good: 3 venues, 1 organizations, 1 places, 2 services, "
              "1 event sources, 1 series, 2 scene links, 1 pages. Left out: 1.\n"
              "Needs a person: none\n"
              "Re-check first: none\n"
              "Links waiting for a page that now exists: none\n"
              "Pages with no rules: 1\n"
              "  example-page (content/freeze/example-page.md)\n");
}

TEST(RegistryCommandTest, CheckListsEveryProblemAndReturnsOne) {
    std::ostringstream output;
    EXPECT_EQ(CheckRegistryCommand(RegistryTest::FixtureFolder("bad").string(), output), 1);
    EXPECT_TRUE(output.str().starts_with("Registry files have 14 problems:\nregistry/not-json.json: "))
        << output.str();

    const RegistryTest::ScratchFolder one({ { "registry/a.json", "{\"x\": []}" } });
    std::ostringstream single;
    EXPECT_EQ(CheckRegistryCommand(one.Path().string(), single), 1);
    // The lists for a person follow the problems, and change nothing.
    EXPECT_EQ(single.str(),
              "Registry files have 1 problem:\nregistry/a.json: unknown key \"x\"\n"
              "Needs a person: none\n"
              "Re-check first: none\n"
              "Links waiting for a page that now exists: none\n"
              "Pages with no rules: none\n");
}

TEST(RegistryCommandTest, AFolderThatIsNotThereIsSaidSo) {
    std::ostringstream output;
    EXPECT_EQ(CheckRegistryCommand("no/such/folder", output), 1);
    EXPECT_EQ(output.str(), "No registry folder at no/such/folder.\n");

    // Nor is a folder with no registry in it an empty, good one.
    const RegistryTest::ScratchFolder other({ { "photos/x.txt", "x" } });
    std::ostringstream wrong;
    EXPECT_EQ(CheckRegistryCommand(other.Path().string(), wrong), 1);
    EXPECT_TRUE(wrong.str().starts_with("No registry folder at ")) << wrong.str();
}

// The Windows gate runs the tests from the program's own folder and the Linux one
// from the folder above it, so these choose their folder and don't count on either.
TEST(RegistryCommandTest, NoFolderIsTheOneBesideTheProgram) {
    const RegistryTest::ScratchFolder elsewhere({ { "photos/x.txt", "x" } });
    const InFolder in(elsewhere.Path());
    EXPECT_EQ(FindRegistryFolder(""), ProgramFolder() / "data");
    EXPECT_EQ(FindRegistryFolder("registry_fixture/good"), ProgramFolder() / "registry_fixture/good");
}

TEST(RegistryCommandTest, AFolderInTheCurrentOneComesBeforeTheOneBesideTheProgram) {
    const RegistryTest::ScratchFolder mine({ { "registry_fixture/good/registry/a.json", "{}" } });
    const InFolder in(mine.Path());
    EXPECT_EQ(FindRegistryFolder("registry_fixture/good"), "registry_fixture/good");
    // Naming none is still the program's own data.
    EXPECT_EQ(FindRegistryFolder(""), ProgramFolder() / "data");
}

TEST(RegistryCommandTest, LoadReportsWhatItAddedAndWhatDiffers) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("RegistryCommandLoad", [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        std::ostringstream checked;
        const auto files = ReadGoodFiles(Good(), checked);
        ASSERT_TRUE(files.has_value()) << checked.str();

        std::ostringstream first;
        EXPECT_EQ(LoadRegistryCommand(transaction, testDb.GetDatabaseHelper(), *files, first), 0);
        EXPECT_EQ(first.str(),
                  "Registry loaded: 11 added, 0 already there.\n"
                  "  Venues: 3 added, 0 already there\n"
                  "  Organizations: 1 added, 0 already there\n"
                  "  Places: 1 added, 0 already there\n"
                  "  Services: 2 added, 0 already there\n"
                  "  Event sources: 1 added, 0 already there\n"
                  "  Series: 1 added, 0 already there\n"
                  "  Scene links: 2 added, 0 already there\n"
                  "  Feed settings left out (this database has no feed columns)\n"
                  "Guide pages: 1 added as drafts, 0 already there.\n"
                  "  Read and publish: example-page (content/freeze/example-page.md)\n"
                  "Left out on purpose: 1.\n");

        transaction.RunSqlStatement(
            "UPDATE venues SET description = 'Mine', url = '' WHERE name = 'Example Tavern'");
        std::ostringstream second;
        EXPECT_EQ(LoadRegistryCommand(transaction, testDb.GetDatabaseHelper(), *files, second), 0);
        EXPECT_TRUE(second.str().starts_with(
            "Registry loaded: 0 added, 11 already there.\n"
            "  Venues: 0 added, 3 already there\n"
            "    example-tavern is different from its file: description, url\n"
            "  Organizations: 0 added, 1 already there\n")) << second.str();
        EXPECT_NE(second.str().find("Guide pages: 0 added as drafts, 1 already there.\nLeft out"),
                  std::string::npos) << second.str();
    });
}

TEST(RegistryCommandTest, ARefusalAndAFailureBothReturnOneAndSayNothingChanged) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("RegistryCommandRefused", [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        const RegistryFiles files = ReadRegistryFiles(Good());

        transaction.RunSqlStatement("UPDATE scene_tags SET slug = 'bears' WHERE slug = 'bear'");
        std::ostringstream failed;
        EXPECT_EQ(LoadRegistryCommand(transaction, testDb.GetDatabaseHelper(), files, failed), 1);
        EXPECT_TRUE(failed.str().starts_with(
            "Registry not loaded, nothing was changed.\n"
            "registry/listings.json venues[0] example-tavern: profile.scene_tags \"bear\" isn't a "
            "scene slug\n")) << failed.str();
        transaction.RunSqlStatement("UPDATE scene_tags SET slug = 'bear' WHERE slug = 'bears'");

        PopulateSampleData(transaction, testDb.GetDatabaseHelper(), 1);
        std::ostringstream refused;
        EXPECT_EQ(LoadRegistryCommand(transaction, testDb.GetDatabaseHelper(), files, refused), 1);
        EXPECT_EQ(refused.str(),
                  "This database holds the sample data, so nothing was loaded. "
                  "Load the registry into a database without it.\n");
    });
}

}  // namespace
}  // namespace Registry
