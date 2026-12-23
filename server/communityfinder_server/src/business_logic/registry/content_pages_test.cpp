#include <cstddef>
#include <iostream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/app_seed_test_support.h"
#include "business_logic/registry/content_rules.h"
#include "business_logic/registry/registry_files.h"
#include "business_logic/registry/registry_loader.h"
#include "business_logic/registry/registry_test_support.h"
#include "test/src/util/database_test_helper.h"

// The real pages, server/communityfinder_server/data, against their own rules. A
// content phase adds its page, its row and its evidence, and no C++.
namespace Registry {
namespace {

TEST(ContentPagesTest, EveryShippedPagePassesItsRules) {
    const RegistryFiles files = ReadRegistryFiles(RegistryTest::DataFolder());
    // What couldn't be read isn't in the lists, so it would pass without a word.
    for (const RegistryProblem& problem : files.problems) ADD_FAILURE() << ToString(problem);
    for (const RegistryProblem& problem : CheckContentRules(files)) ADD_FAILURE() << ToString(problem);
    std::size_t profiles = 0;
    for (const ContentRulesRow& row : ContentRulesRows(files)) profiles += row.profile ? 1 : 0;
    std::cout << "Checked " << ContentRulesRows(files).size() - profiles << " pages and " << profiles
              << " profiles against their rules.\n";
}

TEST(ContentPagesTest, EveryRulesRowHasAPage) {
    const RegistryFiles files = ReadRegistryFiles(RegistryTest::DataFolder());
    for (const ContentRulesRow& row : ContentRulesRows(files)) {
        bool found = false;
        for (const RegistryPage& page : files.pages) found |= !row.profile && page.fileSlug == row.slug;
        for (const RegistryRow& venue : files.Rows(kVenuesArray)) {
            found |= row.profile && venue.Slug() == row.slug && Has(venue.values, "profile");
        }
        EXPECT_TRUE(found) << row.where;
    }
}

TEST(ContentPagesTest, NoContentLoadsFromTheRulesFolders) {
    // Pages and listings put in the rules' folders are never read as either.
    const std::string page = "---\ntitle: \"X\"\nslug: x\nsection: freeze\n---\n\nX.\n";
    const RegistryFiles files = RegistryTest::ReadFiles({
        { "registry/a.json", "{}" },
        { "content_rules/freeze/x.md", page },
        { "content_evidence/freeze/x.md", page },
        { "content_rules/a.json", R"({ "venues": [{ "slug": "x", "name": "X", "city": "Seattle" }] })" },
        { "content_evidence/x.json", R"({ "venues": [{ "slug": "x", "name": "X", "city": "Seattle" }] })" },
    });
    EXPECT_TRUE(files.pages.empty());
    EXPECT_TRUE(files.Rows(kVenuesArray).empty());

    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ContentPagesNothingLoads", [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        const RegistryLoadReport report = LoadRegistry(transaction, testDb.GetDatabaseHelper(), files);
        EXPECT_EQ(report.pages.added, 0);
        for (const RegistryLoadReport::Group& group : report.groups) EXPECT_EQ(group.added, 0) << group.label;
    });
}

}  // namespace
}  // namespace Registry
