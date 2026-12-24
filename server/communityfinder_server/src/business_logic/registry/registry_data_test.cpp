#include <algorithm>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest-spi.h>
#include <gtest/gtest.h>

#include "business_logic/registry/content_rules.h"
#include "business_logic/registry/registry_checker.h"
#include "business_logic/registry/registry_data_test_support.h"
#include "business_logic/registry/registry_files.h"
#include "business_logic/registry/registry_test_support.h"
#include "db_schema/make_database_info.h"

// The real files, server/communityfinder_server/data: a bad row fails the gate.
namespace Registry {
namespace {

std::string Readme() {
    std::ifstream file(RegistryTest::DataFolder() / "README.md", std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

TEST(RegistryDataTest, TheRepoFilesAreGood) {
    const RegistryFiles files = ReadRegistryFiles(RegistryTest::DataFolder());
    for (const RegistryProblem& problem :
         CheckRegistry(files, VocabularyFromSeed(), DbSchema::MakeDatabaseInfo("registry_test"),
                       TodayInSeattle())) {
        ADD_FAILURE() << ToString(problem);
    }
}

TEST(RegistryDataTest, TheKnownBadDomainsAreBlocked) {
    const RegistryFiles files = ReadRegistryFiles(RegistryTest::DataFolder());
    std::set<std::string> domains;
    for (const RegistryRow& row : files.Rows(kBlockedDomainsArray)) {
        domains.insert(TextOf(row.values, "domain"));
    }
    for (const char* domain : { "neighboursnightclub.com", "clubzseattle.com", "comettavern.com",
                                "thegayagenda.fyi" }) {
        EXPECT_TRUE(domains.contains(domain)) << domain;
    }
}

// Someone writing a file goes by the README, so it names every key there is.
TEST(RegistryDataTest, TheReadmeNamesEveryKeyTheParserTakes) {
    const std::string readme = Readme();
    ASSERT_FALSE(readme.empty());
    auto expectNamed = [&](std::string_view name) {
        EXPECT_NE(readme.find("`" + std::string(name) + "`"), std::string::npos) << name;
    };
    for (const ArrayRule& rule : ArrayRules()) {
        expectNamed(rule.name);
        for (const KeyRule& key : rule.keys) expectNamed(key.key);
    }
    for (const auto& keys : { ProfileKeys(), LinkKeys(), PageKeys() }) {
        for (const KeyRule& key : keys) expectNamed(key.key);
    }
    // `min` and `max` are only in the README's example of `words`.
    for (const std::string& key : ContentCheckKeys()) {
        if (key != "min" && key != "max") expectNamed(key);
    }
}

// ... and every slug they may choose from, so nobody has to read the seed.
TEST(RegistryDataTest, TheReadmeNamesEverySlugOfTheVocabulary) {
    const std::string readme = Readme();
    const Vocabulary vocabulary = VocabularyFromSeed();
    for (const auto& [name, slugs] : { std::pair("neighborhood", vocabulary.neighborhoods),
                                       std::pair("scene", vocabulary.scenes),
                                       std::pair("category", vocabulary.categories) }) {
        const std::size_t row = readme.find("\n| " + std::string(name) + " |");
        ASSERT_NE(row, std::string::npos) << name;
        const std::string line = readme.substr(row + 1, readme.find('\n', row + 1) - row - 1);
        for (const std::string& slug : slugs) {
            EXPECT_NE(line.find("`" + slug + "`"), std::string::npos) << name << " " << slug;
        }
        // And no other: each slug is between two backticks.
        EXPECT_EQ(std::count(line.begin(), line.end(), '`'), static_cast<std::ptrdiff_t>(2 * slugs.size()))
            << name;
    }
}

// The README's own example files are good ones.
TEST(RegistryDataTest, TheReadmesExamplesAreGood) {
    const std::string readme = Readme();
    std::size_t from = 0;
    auto block = [&](const std::string& open) {
        const std::size_t start = readme.find(open, from);
        if (start == std::string::npos) return std::string();
        const std::size_t text = start + open.size();
        from = readme.find("\n```", text) + 1;
        return readme.substr(text, from - text);
    };
    const std::string json = block("```json\n");
    const std::string page = block("```markdown\n");
    const std::string rules = block("```json\n");
    const std::string evidence = block("```json\n");
    for (const std::string& example : { json, page, rules, evidence }) ASSERT_FALSE(example.empty());
    EXPECT_EQ(RegistryTest::ProblemsOf({ { "registry/example.json", json },
                                         { "content/freeze/beat-the-freeze.md", page },
                                         { "content_rules/example.json", rules },
                                         { "content_evidence/beat-the-freeze.json", evidence } }),
              std::vector<std::string>{});
}

TEST(RegistryDataTest, ExpectEnteredOrLeftOutNamesWhatIsNeither) {
    ExpectEnteredOrLeftOut("venues", {});
    EXPECT_NONFATAL_FAILURE(ExpectEnteredOrLeftOut("venues", { "no-such-venue-anywhere" }),
                            "no-such-venue-anywhere is neither in venues nor in left_out");
}

}  // namespace
}  // namespace Registry
