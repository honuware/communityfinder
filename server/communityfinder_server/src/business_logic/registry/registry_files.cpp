#include "business_logic/registry/registry_files.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <crow/json.h>

#include "db_schema/event_sources.h"
#include "db_schema/guide_links.h"
#include "db_schema/guide_pages.h"
#include "db_schema/organizations.h"
#include "db_schema/places.h"
#include "db_schema/series.h"
#include "db_schema/service_listings.h"
#include "db_schema/venue_profiles.h"
#include "db_schema/venues.h"

namespace Registry {

namespace {

using enum ValueKind;

constexpr bool kRequired = true;
constexpr bool kOptional = false;

// The keys every listing row has, ahead of its own.
std::vector<KeyRule> ListingKeys(std::string_view slugColumn, std::string_view stampColumn,
                                 std::vector<KeyRule> own) {
    std::vector<KeyRule> keys{
        { "slug", kSlug, kRequired, slugColumn },
        // Required unless the row is unverified, which the checker decides.
        { "verified_on", kDate, kOptional, stampColumn },
        { "sources", kAddressList, kOptional, "" },
        { "note", kText, kRequired, "" },
    };
    keys.insert(keys.end(), own.begin(), own.end());
    return keys;
}

std::vector<ArrayRule> MakeArrayRules() {
    using namespace DbSchema;
    return {
        { kVenuesArray, kVenuesTable, "Venues", true,
          ListingKeys("", kVenuesLastVerifiedAtUs, {
              { "name", kText, kRequired, kVenuesName },
              { "city", kText, kRequired, kVenuesCity },
              { "description", kText, kOptional, kVenuesDescription },
              { "address", kText, kOptional, kVenuesAddress },
              { "state", kText, kOptional, kVenuesState },
              { "zip", kText, kOptional, kVenuesZip },
              { "url", kAddress, kOptional, kVenuesUrl },
              { "latitude", kNumber, kOptional, kVenuesLatitude },
              { "longitude", kNumber, kOptional, kVenuesLongitude },
              { "neighborhood", kNeighborhood, kOptional, kVenuesNeighborhoodId },
              { "status", kText, kOptional, kVenuesStatus },
              { "volatility_tier", kText, kOptional, kVenuesVolatilityTier },
              { "profile", kProfile, kOptional, "" },
          }) },
        { kOrganizationsArray, kOrganizationsTable, "Organizations", true,
          ListingKeys(kOrganizationsSlug, kOrganizationsLastVerifiedAtUs, {
              { "name", kText, kRequired, kOrganizationsName },
              { "org_kind", kText, kRequired, kOrganizationsOrgKind },
              { "description", kText, kOptional, kOrganizationsDescription },
              { "url", kAddress, kOptional, kOrganizationsUrl },
              { "meeting_cadence_text", kText, kOptional, kOrganizationsMeetingCadenceText },
              { "neighborhood", kNeighborhood, kOptional, kOrganizationsNeighborhoodId },
              { "adult", kYesNo, kOptional, kOrganizationsAdult },
              { "status", kText, kOptional, kOrganizationsStatus },
              { "closure_note", kText, kOptional, kOrganizationsClosureNote },
              { "volatility_tier", kText, kOptional, kOrganizationsVolatilityTier },
              { "scene_tags", kSceneList, kOptional, "" },
              { "links", kLinks, kOptional, "" },
          }) },
        { kPlacesArray, kPlacesTable, "Places", true,
          ListingKeys(kPlacesSlug, kPlacesLastVerifiedAtUs, {
              { "name", kText, kRequired, kPlacesName },
              { "place_kind", kText, kRequired, kPlacesPlaceKind },
              { "description", kText, kOptional, kPlacesDescription },
              { "address_text", kText, kOptional, kPlacesAddressText },
              { "neighborhood", kNeighborhood, kOptional, kPlacesNeighborhoodId },
              { "adult", kYesNo, kOptional, kPlacesAdult },
              { "status", kText, kOptional, kPlacesStatus },
              { "volatility_tier", kText, kOptional, kPlacesVolatilityTier },
              { "scene_tags", kSceneList, kOptional, "" },
              { "links", kLinks, kOptional, "" },
          }) },
        { kServicesArray, kServiceListingsTable, "Services", true,
          ListingKeys(kServiceListingsSlug, kServiceListingsLastVerifiedAtUs, {
              { "name", kText, kRequired, kServiceListingsName },
              { "service_kind", kText, kRequired, kServiceListingsServiceKind },
              { "description", kText, kOptional, kServiceListingsDescription },
              { "url", kAddress, kOptional, kServiceListingsUrl },
              { "phone", kText, kOptional, kServiceListingsPhone },
              { "address_text", kText, kOptional, kServiceListingsAddressText },
              { "neighborhood", kNeighborhood, kOptional, kServiceListingsNeighborhoodId },
              { "is_health", kYesNo, kOptional, kServiceListingsIsHealth },
              { "status", kText, kOptional, kServiceListingsStatus },
              { "volatility_tier", kText, kOptional, kServiceListingsVolatilityTier },
          }) },
        // An event source has no slug or stamp: its slug and date stay here.
        { kEventSourcesArray, kEventSourcesTable, "Event sources", true,
          ListingKeys("", "", {
              { "name", kText, kRequired, kEventSourcesName },
              { "kind", kText, kRequired, kEventSourcesKind },
              { "url", kAddress, kOptional, kEventSourcesUrl },
              { "venue", kVenue, kOptional, kEventSourcesVenueId },
              { "enabled", kYesNo, kOptional, kEventSourcesEnabled },
              { "scan_hints", kText, kOptional, kEventSourcesScanHints },
              { "volatility_tier", kText, kOptional, kEventSourcesVolatilityTier },
              { "notes", kText, kOptional, kEventSourcesNotes },
              // EV6's columns, of the same names.
              { "feed_format", kText, kOptional, "feed_format" },
              { "include_text", kText, kOptional, "include_text" },
              { "exclude_text", kText, kOptional, "exclude_text" },
              { "default_category_slugs", kText, kOptional, "default_category_slugs" },
              { "default_scene_tag_slugs", kText, kOptional, "default_scene_tag_slugs" },
              { "feed_permission_note", kText, kOptional, "feed_permission_note" },
          }) },
        { kSeriesArray, kSeriesTable, "Series", true,
          ListingKeys(kSeriesSlug, kSeriesLastVerifiedAtUs, {
              { "title", kText, kRequired, kSeriesTitle },
              { "description", kText, kOptional, kSeriesDescription },
              { "cadence_text", kText, kOptional, kSeriesCadenceText },
              { "url", kAddress, kOptional, kSeriesUrl },
              { "video_url", kAddress, kOptional, kSeriesVideoUrl },
              { "venue", kVenue, kOptional, kSeriesVenueId },
              { "status", kText, kOptional, kSeriesStatus },
              { "volatility_tier", kText, kOptional, kSeriesVolatilityTier },
              { "categories", kCategoryList, kOptional, "" },
              { "scene_tags", kSceneList, kOptional, "" },
          }) },
        { kSceneLinksArray, kGuideLinksTable, "Scene links", false,
          {
              { "scene", kScene, kRequired, "" },
              { "label", kText, kRequired, kGuideLinksLabel },
              { "platform", kText, kRequired, kGuideLinksPlatform },
              { "url", kAddress, kRequired, kGuideLinksUrl },
              { "verified_on", kDate, kRequired, "" },
              { "note", kText, kOptional, "" },
          } },
        { kLeftOutArray, "", "Left out", false,
          {
              { "kind", kText, kRequired, "" },
              { "slug", kSlug, kRequired, "" },
              { "name", kText, kRequired, "" },
              { "reason", kText, kRequired, "" },
              { "checked_on", kDate, kRequired, "" },
          } },
        { kBlockedDomainsArray, "", "Blocked domains", false,
          {
              { "domain", kText, kRequired, "" },
              { "reason", kText, kRequired, "" },
          } },
    };
}

std::string ReadWholeFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("can't be opened");
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

// "a key given twice", or "" when there is none, anywhere in the value.
std::string RepeatedKey(const crow::json::rvalue& value) {
    if (value.t() == crow::json::type::Object) {
        std::vector<std::string> keys = value.keys();
        std::sort(keys.begin(), keys.end());
        const auto repeated = std::adjacent_find(keys.begin(), keys.end());
        if (repeated != keys.end()) return *repeated;
    }
    if (value.t() == crow::json::type::Object || value.t() == crow::json::type::List) {
        for (const crow::json::rvalue& child : value) {
            if (std::string repeated = RepeatedKey(child); !repeated.empty()) return repeated;
        }
    }
    return "";
}

// A folder's files in name order (none when it isn't there). Dot files, such as
// .gitkeep, are left out.
std::vector<std::filesystem::directory_entry> Entries(const std::filesystem::path& folder) {
    std::vector<std::filesystem::directory_entry> entries;
    std::error_code error;
    if (!std::filesystem::is_directory(folder, error)) return entries;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (!entry.path().filename().string().starts_with(".")) entries.push_back(entry);
    }
    std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right) {
        return left.path().filename().string() < right.path().filename().string();
    });
    return entries;
}

// Calls `use(file, name, object)` for each .json file, and reports the rest.
template <class Use>
void ReadJsonFolder(const std::filesystem::path& folder, const std::string& name,
                    std::vector<RegistryProblem>& problems, Use use) {
    for (const auto& entry : Entries(folder / name)) {
        const std::string file = name + "/" + entry.path().filename().string();
        if (!entry.is_regular_file() || entry.path().extension() != ".json") {
            problems.push_back({ file, "isn't a .json file, so nothing reads it" });
            continue;
        }
        try {
            std::string error;
            auto object = ParseJsonObject(ReadWholeFile(entry.path()), error);
            if (object) {
                use(file, entry.path().stem().string(), std::move(*object));
            } else {
                problems.push_back({ file, error });
            }
        } catch (const std::exception& error) {
            problems.push_back({ file, error.what() });
        }
    }
}

void ReadRows(const std::string& file, Json::JsonObject object, RegistryFiles& files) {
    for (auto& [array, value] : object) {
        const auto rule = std::find_if(ArrayRules().begin(), ArrayRules().end(),
                                       [&](const ArrayRule& each) { return each.name == array; });
        if (rule == ArrayRules().end()) {
            files.problems.push_back({ file, "unknown key \"" + array + "\"" });
            continue;
        }
        Json::JsonArray* items = value.TryGetArray();
        if (items == nullptr) {
            files.problems.push_back({ file, "\"" + array + "\" must be a list" });
            continue;
        }
        int index = 0;
        for (Json::Value& item : *items) {
            RegistryRow row{ file, array, index++, {} };
            if (auto* values = item.TryGet<Json::JsonObject>()) {
                row.values = std::move(*values);
                files.rows[array].push_back(std::move(row));
            } else {
                files.problems.push_back({ row.Where(), "must be an object" });
            }
        }
    }
}

void ReadPages(const std::filesystem::path& folder, RegistryFiles& files) {
    for (const auto& section : Entries(folder / "content")) {
        const std::string sectionName = section.path().filename().string();
        if (!section.is_directory()) {
            files.problems.push_back({ "content/" + sectionName,
                                       "isn't in a section's folder (content/{section}/{slug}.md)" });
            continue;
        }
        for (const auto& entry : Entries(section.path())) {
            RegistryPage page;
            page.file = "content/" + sectionName + "/" + entry.path().filename().string();
            page.folderSection = sectionName;
            page.fileSlug = entry.path().stem().string();
            if (!entry.is_regular_file() || entry.path().extension() != ".md") {
                files.problems.push_back({ page.file, "isn't a page (content/{section}/{slug}.md)" });
                continue;
            }
            try {
                page.frontMatter = ParseFrontMatter(ReadWholeFile(entry.path()));
                files.pages.push_back(std::move(page));
            } catch (const std::exception& error) {
                files.problems.push_back({ page.file, error.what() });
            }
        }
    }
}

}  // namespace

std::string ToString(const RegistryProblem& problem) {
    return problem.where + ": " + problem.message;
}

const std::vector<ArrayRule>& ArrayRules() {
    static const std::vector<ArrayRule> rules = MakeArrayRules();
    return rules;
}

const ArrayRule& ArrayRuleNamed(std::string_view name) {
    for (const ArrayRule& rule : ArrayRules()) {
        if (rule.name == name) return rule;
    }
    throw std::invalid_argument("No registry array named " + std::string(name));
}

const std::vector<KeyRule>& ProfileKeys() {
    static const std::vector<KeyRule> keys{
        { "crowd_vibe", kText, kOptional, DbSchema::kVenueProfilesCrowdVibe },
        { "price_band", kText, kOptional, DbSchema::kVenueProfilesPriceBand },
        { "adult", kYesNo, kOptional, DbSchema::kVenueProfilesAdult },
        { "closure_note", kText, kOptional, DbSchema::kVenueProfilesClosureNote },
        { "volatility_tier", kText, kOptional, DbSchema::kVenueProfilesVolatilityTier },
        { "scene_tags", kSceneList, kOptional, "" },
        { "links", kLinks, kOptional, "" },
        { "verified_on", kDate, kOptional, DbSchema::kVenueProfilesLastVerifiedAtUs },
    };
    return keys;
}

const std::vector<KeyRule>& LinkKeys() {
    static const std::vector<KeyRule> keys{
        { "label", kText, kRequired, DbSchema::kGuideLinksLabel },
        { "platform", kText, kRequired, DbSchema::kGuideLinksPlatform },
        { "url", kAddress, kRequired, DbSchema::kGuideLinksUrl },
    };
    return keys;
}

const std::vector<KeyRule>& PageKeys() {
    static const std::vector<KeyRule> keys{
        { "title", kText, kRequired, DbSchema::kGuidePagesTitle },
        { "slug", kSlug, kRequired, DbSchema::kGuidePagesSlug },
        { "section", kText, kRequired, DbSchema::kGuidePagesSection },
        { "adult", kYesNo, kOptional, DbSchema::kGuidePagesAdult },
        { "volatility_tier", kText, kOptional, DbSchema::kGuidePagesVolatilityTier },
        { "scene_tags", kSceneList, kOptional, "" },
        { "verified_on", kDate, kRequired, DbSchema::kGuidePagesLastVerifiedAtUs },
        { "sources", kAddressList, kRequired, "" },
        { "note", kText, kOptional, "" },
    };
    return keys;
}

bool IsFeedKey(std::string_view key) {
    static const std::set<std::string_view> keys{
        "feed_format", "include_text", "exclude_text",
        "default_category_slugs", "default_scene_tag_slugs", "feed_permission_note",
    };
    return keys.contains(key);
}

bool Has(const Json::JsonObject& values, std::string_view key) {
    return values.contains(std::string(key));
}

std::string TextOf(const Json::JsonObject& values, std::string_view key) {
    const auto found = values.find(std::string(key));
    if (found == values.end()) return "";
    const auto* text = found->second.TryGet<std::string>();
    return text != nullptr ? *text : "";
}

std::vector<std::string> TextListOf(const Json::JsonObject& values, std::string_view key) {
    std::vector<std::string> list;
    const auto found = values.find(std::string(key));
    if (found == values.end()) return list;
    if (const Json::JsonArray* items = found->second.TryGetArray()) {
        for (const Json::Value& item : *items) {
            if (const auto* text = item.TryGet<std::string>()) list.push_back(*text);
        }
    }
    return list;
}

const Json::JsonObject* ObjectOf(const Json::JsonObject& values, std::string_view key) {
    const auto found = values.find(std::string(key));
    return found == values.end() ? nullptr : found->second.TryGet<Json::JsonObject>();
}

std::vector<const Json::JsonObject*> ObjectListOf(
    const Json::JsonObject& values, std::string_view key) {
    std::vector<const Json::JsonObject*> list;
    const auto found = values.find(std::string(key));
    if (found == values.end()) return list;
    if (const Json::JsonArray* items = found->second.TryGetArray()) {
        for (const Json::Value& item : *items) {
            if (const auto* object = item.TryGet<Json::JsonObject>()) list.push_back(object);
        }
    }
    return list;
}

std::string RegistryRow::Where() const {
    std::string where = file + " " + array + "[" + std::to_string(index) + "]";
    // What a person would look for: its slug, or the nearest thing it has.
    for (std::string_view key : { "slug", "scene", "domain" }) {
        if (const std::string name = TextOf(values, key); !name.empty()) return where + " " + name;
    }
    return where;
}

std::string RegistryPage::Text(std::string_view key) const {
    const auto found = frontMatter.values.find(std::string(key));
    if (found == frontMatter.values.end()) return "";
    const auto* text = std::get_if<std::string>(&found->second.data);
    return text != nullptr ? *text : "";
}

std::vector<std::string> RegistryPage::TextList(std::string_view key) const {
    const auto found = frontMatter.values.find(std::string(key));
    if (found == frontMatter.values.end()) return {};
    const auto* list = std::get_if<std::vector<std::string>>(&found->second.data);
    return list != nullptr ? *list : std::vector<std::string>{};
}

bool RegistryPage::YesNo(std::string_view key) const {
    const auto found = frontMatter.values.find(std::string(key));
    if (found == frontMatter.values.end()) return false;
    const bool* yes = std::get_if<bool>(&found->second.data);
    return yes != nullptr && *yes;
}

int RegistryPage::LineOf(std::string_view key) const {
    const auto found = frontMatter.values.find(std::string(key));
    return found == frontMatter.values.end() ? 1 : found->second.line;
}

const std::vector<RegistryRow>& RegistryFiles::Rows(std::string_view array) const {
    static const std::vector<RegistryRow> none;
    const auto found = rows.find(array);
    return found == rows.end() ? none : found->second;
}

std::optional<Json::JsonObject> ParseJsonObject(std::string_view text, std::string& error) {
    const std::string normalized = NormalizeFileText(text);
    const crow::json::rvalue parsed = crow::json::load(normalized);
    if (!parsed) {
        error = "isn't valid JSON";
        return std::nullopt;
    }
    if (parsed.t() != crow::json::type::Object) {
        error = "must be one JSON object";
        return std::nullopt;
    }
    if (const std::string repeated = RepeatedKey(parsed); !repeated.empty()) {
        error = "gives \"" + repeated + "\" twice in one object";
        return std::nullopt;
    }
    Json::Value value = Json::detail::FromCrow(parsed);
    return std::move(value.Get<Json::JsonObject>());
}

RegistryFiles ReadRegistryFiles(const std::filesystem::path& folder) {
    RegistryFiles files;
    ReadJsonFolder(folder, "registry", files.problems,
                   [&](const std::string& file, const std::string&, Json::JsonObject object) {
                       ReadRows(file, std::move(object), files);
                   });
    ReadPages(folder, files);
    ReadJsonFolder(folder, "content_rules", files.problems,
                   [&](const std::string& file, const std::string& name, Json::JsonObject object) {
                       files.rules.push_back({ file, name, std::move(object) });
                   });
    ReadJsonFolder(folder, "content_evidence", files.problems,
                   [&](const std::string& file, const std::string& name, Json::JsonObject object) {
                       files.evidence.push_back({ file, name, std::move(object) });
                   });
    return files;
}

}  // namespace Registry
