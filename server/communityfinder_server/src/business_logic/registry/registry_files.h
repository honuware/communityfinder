#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <ostream>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "business_logic/registry/front_matter.h"
#include "util/json_value.h"

// GD4: the guide's listings and pages as files in the repo (data/README.md
// describes them for whoever writes one). This reads a folder of them into plain
// rows and pages, and holds the one table of which keys each kind of row takes.
// The checker, the loader and the README's own test all go by that table.
namespace Registry {

// One thing wrong with the files. `where` names the file and the row or line:
//   registry/venues.json venues[3] example-tavern
//   content/freeze/x.md:7
struct RegistryProblem {
    std::string where;
    std::string message;
};

// "where: message"
std::string ToString(const RegistryProblem& problem);

enum class ValueKind {
    kText,
    kAddress,           // text: an http(s) address
    kDate,              // text: YYYY-MM-DD, not in the future
    kSlug,              // text: kebab-case
    kYesNo,
    kNumber,
    kTextList,
    kAddressList,
    kNeighborhood,      // text: a vocabulary slug
    kScene,             // text: a vocabulary slug
    kSceneList,
    kCategoryList,
    kVenue,             // text: a venue's slug in the files
    kLinks,             // objects of LinkKeys()
    kProfile,           // an object of ProfileKeys()
};

struct KeyRule {
    std::string_view key;
    ValueKind kind = ValueKind::kText;
    bool required = false;
    // The column it fills; empty when it fills none, or not simply its own.
    std::string_view column;
};

struct ArrayRule {
    std::string_view name;   // the file's key: "services"
    std::string_view table;  // "service_listings"; empty when no table is filled
    std::string_view label;  // for a report: "Services"
    bool listing = false;    // carries slug, verified_on, sources and note
    std::vector<KeyRule> keys;
};

inline constexpr std::string_view kVenuesArray = "venues";
inline constexpr std::string_view kOrganizationsArray = "organizations";
inline constexpr std::string_view kPlacesArray = "places";
inline constexpr std::string_view kServicesArray = "services";
inline constexpr std::string_view kEventSourcesArray = "event_sources";
inline constexpr std::string_view kSeriesArray = "series";
inline constexpr std::string_view kSceneLinksArray = "scene_links";
inline constexpr std::string_view kLeftOutArray = "left_out";
inline constexpr std::string_view kBlockedDomainsArray = "blocked_domains";

// Every array a registry file may hold, in the order the loader writes them.
const std::vector<ArrayRule>& ArrayRules();
const ArrayRule& ArrayRuleNamed(std::string_view name);

// A venue's `profile` object, and one item of a `links` array.
const std::vector<KeyRule>& ProfileKeys();
const std::vector<KeyRule>& LinkKeys();

// A page's front matter.
const std::vector<KeyRule>& PageKeys();

// EV6's feed settings, which event_sources may not have columns for yet.
bool IsFeedKey(std::string_view key);

// A row's value for a key, or empty/false/nothing when it isn't there or is of
// another type (which the checker has reported).
std::string TextOf(const Json::JsonObject& values, std::string_view key);
std::vector<std::string> TextListOf(const Json::JsonObject& values, std::string_view key);
const Json::JsonObject* ObjectOf(const Json::JsonObject& values, std::string_view key);
std::vector<const Json::JsonObject*> ObjectListOf(
    const Json::JsonObject& values, std::string_view key);
bool Has(const Json::JsonObject& values, std::string_view key);

// One row of one array.
struct RegistryRow {
    std::string file;   // "registry/venues.json"
    std::string array;  // "venues"
    int index = 0;      // its place in that file's array, from 0
    Json::JsonObject values;

    std::string Slug() const { return TextOf(values, "slug"); }
    std::string Where() const;
};

// One guide page.
struct RegistryPage {
    std::string file;           // "content/freeze/beat-the-freeze.md"
    std::string folderSection;  // "freeze"
    std::string fileSlug;       // "beat-the-freeze"
    FrontMatter frontMatter;

    std::string Text(std::string_view key) const;
    std::vector<std::string> TextList(std::string_view key) const;
    bool YesNo(std::string_view key) const;
    // The line a key is on, or the front matter's first when it isn't there.
    int LineOf(std::string_view key) const;
    std::string Where(int line) const { return file + ":" + std::to_string(line); }
};

// One JSON file of content_rules or content_evidence, whose shape the content
// checker (content_rules.h) knows.
struct ContentCheckFile {
    std::string file;  // "content_rules/gd5-1.json"
    std::string name;  // "gd5-1"
    Json::JsonObject values;
};

struct RegistryFiles {
    // Array name to its rows, file by file in name order.
    std::map<std::string, std::vector<RegistryRow>, std::less<>> rows;
    std::vector<RegistryPage> pages;
    // For the checker only: nothing in these ever reaches a database.
    std::vector<ContentCheckFile> rules;
    std::vector<ContentCheckFile> evidence;
    // What couldn't be read at all. CheckRegistry reports them with the rest.
    std::vector<RegistryProblem> problems;

    const std::vector<RegistryRow>& Rows(std::string_view array) const;
};

// Reads `folder`'s registry, content, content_rules and content_evidence.
// Every other folder is ignored. Never throws for what a file says.
RegistryFiles ReadRegistryFiles(const std::filesystem::path& folder);

// A JSON object read strictly: nothing, with `error` filled, when the text isn't
// JSON, isn't an object, or gives one key twice (JSON readers keep one of the
// two, so the other would be lost without a word).
std::optional<Json::JsonObject> ParseJsonObject(std::string_view text, std::string& error);

}  // namespace Registry
