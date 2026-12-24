#include "business_logic/registry/registry_files.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/registry/registry_test_support.h"

namespace Registry {
namespace {

using RegistryTest::ReadFiles;

TEST(RegistryFilesTest, ReadsEveryFileInNameOrder) {
    const RegistryFiles files = ReadFiles({
        { "registry/b.json", R"({"places": [{"slug": "third"}]})" },
        { "registry/a.json", R"({"places": [{"slug": "first"}, {"slug": "second"}]})" },
        { "content/health/b.md", "---\nslug: b\n---\nB" },
        { "content/freeze/a.md", "---\nslug: a\n---\nA" },
        { "content/.gitkeep", "" },
    });
    EXPECT_TRUE(files.problems.empty());
    const std::vector<RegistryRow>& places = files.Rows("places");
    ASSERT_EQ(places.size(), 3u);
    EXPECT_EQ(places[1].Where(), "registry/a.json places[1] second");
    EXPECT_EQ(places[2].Where(), "registry/b.json places[0] third");
    ASSERT_EQ(files.pages.size(), 2u);
    EXPECT_EQ(files.pages[0].file, "content/freeze/a.md");
    EXPECT_EQ(files.pages[0].folderSection, "freeze");
    EXPECT_EQ(files.pages[0].fileSlug, "a");
    EXPECT_TRUE(files.Rows("venues").empty());
}

TEST(RegistryFilesTest, OtherFoldersAreIgnored) {
    const RegistryFiles files = ReadFiles({
        { "registry/a.json", R"({"places": []})" },
        { "photos/x.txt", "x" },
        { "README.md", "x" },
    });
    EXPECT_TRUE(files.problems.empty());
    EXPECT_TRUE(files.pages.empty());
}

// A file that nothing reads would be work lost without a word.
TEST(RegistryFilesTest, SaysWhatItCouldNotRead) {
    const RegistryFiles files = ReadFiles({
        { "registry/broken.json", R"({"places": [})" },
        { "registry/list.json", "[]" },
        { "registry/notes.txt", "x" },
        { "registry/twice.json", R"({"places": [{"slug": "a", "slug": "b"}]})" },
        { "registry/unknown.json", R"({"locations": []})" },
        { "registry/wrong.json", R"({"places": {}, "venues": ["x"]})" },
        { "content/loose.md", "x" },
        { "content/freeze/page.txt", "x" },
    });
    std::vector<std::string> lines;
    for (const RegistryProblem& problem : files.problems) lines.push_back(ToString(problem));
    EXPECT_EQ(lines, (std::vector<std::string>{
        "registry/broken.json: isn't valid JSON",
        "registry/list.json: must be one JSON object",
        "registry/notes.txt: isn't a .json file, so nothing reads it",
        "registry/twice.json: gives \"slug\" twice in one object",
        "registry/unknown.json: unknown key \"locations\"",
        "registry/wrong.json: \"places\" must be a list",
        "registry/wrong.json venues[0]: must be an object",
        "content/freeze/page.txt: isn't a page (content/{section}/{slug}.md)",
        "content/loose.md: isn't in a section's folder (content/{section}/{slug}.md)",
    }));
}

TEST(RegistryFilesTest, JsonMayHaveCrlfAndAByteOrderMark) {
    const RegistryFiles files =
        ReadFiles({ { "registry/a.json", "\xEF\xBB\xBF{\r\n\"places\": [{\"slug\": \"a\"}]\r\n}\r\n" } });
    EXPECT_TRUE(files.problems.empty());
    EXPECT_EQ(files.Rows("places").size(), 1u);
}

}  // namespace
}  // namespace Registry
