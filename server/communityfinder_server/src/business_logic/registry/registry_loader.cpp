#include "business_logic/registry/registry_loader.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string_view>

#include "business_logic/events/event_ical.h"
#include "business_logic/populate_sample_data.h"
#include "db_schema/categories.h"
#include "db_schema/event_sources.h"
#include "db_schema/guide_links.h"
#include "db_schema/guide_pages.h"
#include "db_schema/neighborhoods.h"
#include "db_schema/organizations.h"
#include "db_schema/places.h"
#include "db_schema/scene_tags.h"
#include "db_schema/series.h"
#include "db_schema/service_listings.h"
#include "db_schema/venue_profiles.h"
#include "db_schema/venues.h"
#include "sql_util/table_helpers/event_sources.h"
#include "sql_util/table_helpers/guide_links.h"
#include "sql_util/table_helpers/guide_page_scene_tag_assignments.h"
#include "sql_util/table_helpers/guide_pages.h"
#include "sql_util/table_helpers/organization_scene_tag_assignments.h"
#include "sql_util/table_helpers/organizations.h"
#include "sql_util/table_helpers/place_scene_tag_assignments.h"
#include "sql_util/table_helpers/places.h"
#include "sql_util/table_helpers/series.h"
#include "sql_util/table_helpers/series_category_assignments.h"
#include "sql_util/table_helpers/series_scene_tag_assignments.h"
#include "sql_util/table_helpers/service_listings.h"
#include "sql_util/table_helpers/venue_profile_scene_tag_assignments.h"
#include "sql_util/table_helpers/venue_profiles.h"
#include "sql_util/table_helpers/venues.h"
#include "util/date_time_util.h"
#include "util/types.h"

namespace Registry {

namespace {

constexpr int kLinkSortStep = 10;
constexpr std::string_view kDefaultState = "WA";
constexpr int kNoonMinutes = 12 * 60;

using IdBySlug = std::map<std::string, int64_t>;

std::string Column(const KeyValueTable& row, std::string_view column) {
    const auto found = row.find(std::string(column));
    return found == row.end() ? "" : found->second;
}

int64_t IdOf(const KeyValueTable& row) {
    return std::stoll(row.at("id"));
}

std::string ProblemLines(const std::vector<RegistryProblem>& problems) {
    std::string lines;
    for (const RegistryProblem& problem : problems) {
        lines += (lines.empty() ? "" : "\n") + ToString(problem);
    }
    return lines;
}

// Noon in Seattle on the date, in microseconds: whichever way a page shows it,
// it is that day and that month.
std::string NoonInSeattle(const std::string& date) {
    using namespace std::chrono;
    const year_month_day day(year(std::stoi(date.substr(0, 4))),
                             month(static_cast<unsigned>(std::stoi(date.substr(5, 2)))),
                             std::chrono::day(static_cast<unsigned>(std::stoi(date.substr(8, 2)))));
    const int64_t token = duration_cast<microseconds>(sys_days(day).time_since_epoch()).count();
    return StringFromInt(DateTimeUtil::CalendarDateWallClockToUs(
        token, kNoonMinutes, Events::kEventsTimeZone));
}

IdBySlug IdsOf(Transaction& transaction, std::string_view table) {
    IdBySlug ids;
    for (const auto& row : transaction.RunSqlStatementReturningStringTable(
             "SELECT slug, id FROM " + std::string(table))) {
        ids[row.at(0)] = std::stoll(row.at(1));
    }
    return ids;
}

std::set<std::string> SlugsOf(const IdBySlug& ids) {
    std::set<std::string> slugs;
    for (const auto& [slug, id] : ids) slugs.insert(slug);
    return slugs;
}

class Loader {
public:
    Loader(Transaction& transaction, DatabaseHelper databaseHelper, const RegistryFiles& files)
        : transaction_(transaction), databaseHelper_(databaseHelper), files_(files),
          neighborhoodIds_(IdsOf(transaction, DbSchema::kNeighborhoodsTable)),
          sceneIds_(IdsOf(transaction, DbSchema::kSceneTagsTable)),
          categoryIds_(IdsOf(transaction, DbSchema::kCategoriesTable)) {
        for (const auto& row : transaction.RunSqlStatementReturningStringTable(
                 "SELECT column_name FROM information_schema.columns "
                 "WHERE table_schema = current_schema() AND table_name = $1",
                 std::string(DbSchema::kEventSourcesTable))) {
            eventSourceColumns_.insert(row.at(0));
        }
    }

    RegistryLoadReport Run() {
        Rows(kVenuesArray, [&](const RegistryRow& row) { Venue(row); });
        Rows(kOrganizationsArray, [&](const RegistryRow& row) { Organization(row); });
        Rows(kPlacesArray, [&](const RegistryRow& row) { Place(row); });
        Rows(kServicesArray, [&](const RegistryRow& row) { Service(row); });
        Rows(kEventSourcesArray, [&](const RegistryRow& row) { EventSource(row); });
        Rows(kSeriesArray, [&](const RegistryRow& row) { Series(row); });
        Rows(kSceneLinksArray, [&](const RegistryRow& row) { SceneLink(row); });
        report_.pages.label = "Guide pages";
        for (const RegistryPage& page : files_.pages) {
            Naming(page.file + " " + page.fileSlug, [&] { Page(page); });
        }
        report_.leftOut = static_cast<int>(files_.Rows(kLeftOutArray).size());
        return std::move(report_);
    }

private:
    // Runs `work`, and says which row it was when the database refuses it.
    template <class Work>
    static void Naming(const std::string& where, Work work) {
        try {
            work();
        } catch (const std::exception& error) {
            throw RegistryLoadError({ { where, error.what() } });
        }
    }

    void Rows(std::string_view array, const std::function<void(const RegistryRow&)>& load) {
        report_.groups.push_back({ std::string(ArrayRuleNamed(array).label), 0, 0, {}, {} });
        for (const RegistryRow& row : files_.Rows(array)) {
            Naming(row.Where(), [&] { load(row); });
        }
    }

    RegistryLoadReport::Group& Group() { return report_.groups.back(); }

    // ---- file values to column values ----

    // The columns `rules` fill from `values`: only the keys given, so a column's
    // default holds for the rest. `keys`, when asked for, is which key each is.
    KeyValueTable ColumnsFrom(const Json::JsonObject& values, const std::vector<KeyRule>& rules,
                              std::map<std::string, std::string>* keys = nullptr) const {
        KeyValueTable columns;
        for (const KeyRule& rule : rules) {
            const auto found = values.find(std::string(rule.key));
            if (rule.column.empty() || found == values.end()) continue;
            const std::string column(rule.column);
            columns[column] = ColumnValue(rule, found->second);
            if (keys != nullptr) (*keys)[column] = std::string(rule.key);
        }
        return columns;
    }

    std::string ColumnValue(const KeyRule& rule, const Json::Value& value) const {
        if (const bool* yes = value.TryGet<bool>()) return *yes ? "true" : "false";
        const auto* text = value.TryGet<std::string>();
        if (text == nullptr) return value.ToString();  // a number
        switch (rule.kind) {
            case ValueKind::kDate: return NoonInSeattle(*text);
            case ValueKind::kNeighborhood: return StringFromInt(neighborhoodIds_.at(*text));
            case ValueKind::kVenue: return StringFromInt(venueIds_.at(*text));
            default: return *text;
        }
    }

    // ---- what a row that's there already says differently ----

    static bool Same(const std::string& stored, const std::string& wanted) {
        if (stored == wanted) return true;
        if ((stored == "t" && wanted == "true") || (stored == "f" && wanted == "false")) return true;
        // 47.6 and 47.600000000000001 are the same latitude.
        const auto number = [](const std::string& text) -> std::optional<double> {
            if (text.find_first_not_of("0123456789.-+eE") != std::string::npos || text.empty()
                || text.find('.') == std::string::npos) {
                return std::nullopt;
            }
            try {
                std::size_t used = 0;
                const double value = std::stod(text, &used);
                return used == text.size() ? std::optional(value) : std::nullopt;
            } catch (const std::exception&) {
                return std::nullopt;
            }
        };
        const auto left = number(stored);
        const auto right = number(wanted);
        return left && right && *left == *right;
    }

    std::vector<std::string> DifferentKeys(const KeyValueTable& stored, const Json::JsonObject& values,
                                           const std::vector<KeyRule>& rules) const {
        std::map<std::string, std::string> keys;
        std::vector<std::string> different;
        const KeyValueTable wanted = ColumnsFrom(values, rules, &keys);
        // In the order the README lists the keys, not the alphabet's.
        for (const KeyRule& rule : rules) {
            const auto column = wanted.find(std::string(rule.column));
            if (rule.column.empty() || column == wanted.end() || !stored.contains(column->first)) {
                continue;
            }
            if (!Same(Column(stored, rule.column), column->second)) {
                different.push_back(keys.at(column->first));
            }
        }
        return different;
    }

    void AlreadyThere(RegistryLoadReport::Group& group, const std::string& slug,
                      std::vector<std::string> different) {
        ++group.alreadyThere;
        if (different.empty()) return;
        // A venue and its profile may both name verified_on.
        std::vector<std::string> keys;
        for (std::string& key : different) {
            if (std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(std::move(key));
        }
        group.different.push_back({ slug, std::move(keys) });
    }

    static void CompareSlugs(const KeyValueTableArray& stored, std::string_view column,
                             const Json::JsonObject& values, std::string_view key,
                             std::vector<std::string>& different) {
        if (!Has(values, key)) return;
        std::set<std::string> there;
        for (const KeyValueTable& row : stored) there.insert(Column(row, column));
        const std::vector<std::string> wanted = TextListOf(values, key);
        if (there != std::set<std::string>(wanted.begin(), wanted.end())) {
            different.emplace_back(key);
        }
    }

    static void CompareLinks(const KeyValueTableArray& stored, const Json::JsonObject& values,
                             std::vector<std::string>& different) {
        if (!Has(values, "links")) return;
        const std::vector<const Json::JsonObject*> wanted = ObjectListOf(values, "links");
        const bool same = std::equal(
            stored.begin(), stored.end(), wanted.begin(), wanted.end(),
            [](const KeyValueTable& row, const Json::JsonObject* link) {
                return Column(row, DbSchema::kGuideLinksLabel) == TextOf(*link, "label")
                    && Column(row, DbSchema::kGuideLinksPlatform) == TextOf(*link, "platform")
                    && Column(row, DbSchema::kGuideLinksUrl) == TextOf(*link, "url");
            });
        if (!same) different.emplace_back("links");
    }

    // ---- tags and links ----

    void AssignScenes(const Json::JsonObject& values, const std::function<void(int64_t)>& assign) {
        for (const std::string& slug : TextListOf(values, "scene_tags")) assign(sceneIds_.at(slug));
    }

    void AddLinks(const Json::JsonObject& values, std::string_view parentColumn, int64_t parentId) {
        int sortOrder = 0;
        for (const Json::JsonObject* link : ObjectListOf(values, "links")) {
            sortOrder += kLinkSortStep;
            AddLink(*link, LinkKeys(), parentColumn, parentId, sortOrder);
        }
    }

    void AddLink(const Json::JsonObject& link, const std::vector<KeyRule>& rules,
                 std::string_view parentColumn, int64_t parentId, int sortOrder) {
        KeyValueTable columns = ColumnsFrom(link, rules);
        columns[std::string(parentColumn)] = StringFromInt(parentId);
        columns[std::string(DbSchema::kGuideLinksSortOrder)] = StringFromInt(sortOrder);
        TableHelpers::GuideLinks(databaseHelper_).AddLink(transaction_, columns);
    }

    // ---- each kind of row ----

    void Venue(const RegistryRow& row) {
        const std::vector<KeyRule>& rules = ArrayRuleNamed(kVenuesArray).keys;
        TableHelpers::Venues venues(databaseHelper_);
        TableHelpers::VenueProfiles profiles(databaseHelper_);
        const std::string slug = row.Slug();
        const Json::JsonObject* profile = ObjectOf(row.values, "profile");

        KeyValueTable storedProfile;
        KeyValueTable storedVenue;
        if (profile != nullptr) storedProfile = profiles.GetProfileBySlug(transaction_, slug);
        if (!storedProfile.empty()) {
            storedVenue = venues.GetVenue(
                transaction_, std::stoll(storedProfile.at(std::string(DbSchema::kVenueProfilesVenueId))));
        } else {
            storedVenue = venues.GetVenueByNameAndCity(
                transaction_, TextOf(row.values, "name"), TextOf(row.values, "city"));
        }

        if (storedVenue.empty()) {
            KeyValueTable columns = ColumnsFrom(row.values, rules);
            columns.try_emplace(std::string(DbSchema::kVenuesState), kDefaultState);
            const int64_t venueId = venues.AddVenue(transaction_, columns);
            venueIds_[slug] = venueId;
            if (profile != nullptr) AddProfile(row, *profile, venueId);
            ++Group().added;
            return;
        }

        const int64_t venueId = IdOf(storedVenue);
        venueIds_[slug] = venueId;
        std::vector<std::string> different = DifferentKeys(storedVenue, row.values, rules);
        if (profile != nullptr) {
            if (storedProfile.empty()) {
                storedProfile = profiles.GetProfileByVenueId(transaction_, venueId);
                // The venue's page has another address than the file's.
                if (!storedProfile.empty()) different.emplace_back("slug");
            }
            if (storedProfile.empty()) {
                AddProfile(row, *profile, venueId);
                Group().gainedProfile.push_back(slug);
            } else {
                const int64_t profileId = IdOf(storedProfile);
                const std::vector<std::string> own =
                    DifferentKeys(storedProfile, ProfileValues(row, *profile), ProfileKeys());
                different.insert(different.end(), own.begin(), own.end());
                CompareSlugs(TableHelpers::VenueProfileSceneTagAssignments(databaseHelper_)
                                 .GetForVenueProfile(transaction_, profileId),
                             TableHelpers::kVenueProfileSceneTagAssignmentsSceneTagSlug, *profile,
                             "scene_tags", different);
                CompareLinks(TableHelpers::GuideLinks(databaseHelper_)
                                 .GetLinksForVenueProfile(transaction_, profileId),
                             *profile, different);
            }
        }
        AlreadyThere(Group(), slug, std::move(different));
    }

    // The profile, checked when the venue was unless it says otherwise.
    static Json::JsonObject ProfileValues(const RegistryRow& row, const Json::JsonObject& profile) {
        Json::JsonObject values = profile;
        if (!Has(values, "verified_on") && Has(row.values, "verified_on")) {
            values["verified_on"] = row.values.at("verified_on");
        }
        return values;
    }

    void AddProfile(const RegistryRow& row, const Json::JsonObject& profile, int64_t venueId) {
        KeyValueTable columns = ColumnsFrom(ProfileValues(row, profile), ProfileKeys());
        columns[std::string(DbSchema::kVenueProfilesVenueId)] = StringFromInt(venueId);
        columns[std::string(DbSchema::kVenueProfilesSlug)] = row.Slug();
        const int64_t profileId =
            TableHelpers::VenueProfiles(databaseHelper_).AddProfile(transaction_, columns);
        TableHelpers::VenueProfileSceneTagAssignments scenes(databaseHelper_);
        AssignScenes(profile, [&](int64_t id) { scenes.Assign(transaction_, profileId, id); });
        AddLinks(profile, DbSchema::kGuideLinksVenueProfileId, profileId);
    }

    void Organization(const RegistryRow& row) {
        const std::vector<KeyRule>& rules = ArrayRuleNamed(kOrganizationsArray).keys;
        TableHelpers::Organizations organizations(databaseHelper_);
        TableHelpers::OrganizationSceneTagAssignments scenes(databaseHelper_);
        const KeyValueTable stored = organizations.GetOrganizationBySlug(transaction_, row.Slug());
        if (stored.empty()) {
            const int64_t id = organizations.AddOrganization(transaction_, ColumnsFrom(row.values, rules));
            AssignScenes(row.values, [&](int64_t scene) { scenes.Assign(transaction_, id, scene); });
            AddLinks(row.values, DbSchema::kGuideLinksOrganizationId, id);
            ++Group().added;
            return;
        }
        std::vector<std::string> different = DifferentKeys(stored, row.values, rules);
        CompareSlugs(scenes.GetForOrganization(transaction_, IdOf(stored)),
                     TableHelpers::kOrganizationSceneTagAssignmentsSceneTagSlug, row.values,
                     "scene_tags", different);
        CompareLinks(TableHelpers::GuideLinks(databaseHelper_)
                         .GetLinksForOrganization(transaction_, IdOf(stored)),
                     row.values, different);
        AlreadyThere(Group(), row.Slug(), std::move(different));
    }

    void Place(const RegistryRow& row) {
        const std::vector<KeyRule>& rules = ArrayRuleNamed(kPlacesArray).keys;
        TableHelpers::Places places(databaseHelper_);
        TableHelpers::PlaceSceneTagAssignments scenes(databaseHelper_);
        const KeyValueTable stored = places.GetPlaceBySlug(transaction_, row.Slug());
        if (stored.empty()) {
            const int64_t id = places.AddPlace(transaction_, ColumnsFrom(row.values, rules));
            AssignScenes(row.values, [&](int64_t scene) { scenes.Assign(transaction_, id, scene); });
            AddLinks(row.values, DbSchema::kGuideLinksPlaceId, id);
            ++Group().added;
            return;
        }
        std::vector<std::string> different = DifferentKeys(stored, row.values, rules);
        CompareSlugs(scenes.GetForPlace(transaction_, IdOf(stored)),
                     TableHelpers::kPlaceSceneTagAssignmentsSceneTagSlug, row.values,
                     "scene_tags", different);
        CompareLinks(
            TableHelpers::GuideLinks(databaseHelper_).GetLinksForPlace(transaction_, IdOf(stored)),
            row.values, different);
        AlreadyThere(Group(), row.Slug(), std::move(different));
    }

    void Service(const RegistryRow& row) {
        const std::vector<KeyRule>& rules = ArrayRuleNamed(kServicesArray).keys;
        TableHelpers::ServiceListings services(databaseHelper_);
        const KeyValueTable stored = services.GetServiceListingBySlug(transaction_, row.Slug());
        if (stored.empty()) {
            services.AddServiceListing(transaction_, ColumnsFrom(row.values, rules));
            ++Group().added;
            return;
        }
        AlreadyThere(Group(), row.Slug(), DifferentKeys(stored, row.values, rules));
    }

    void EventSource(const RegistryRow& row) {
        std::vector<KeyRule> rules = ArrayRuleNamed(kEventSourcesArray).keys;
        std::erase_if(rules, [&](const KeyRule& rule) {
            if (!IsFeedKey(rule.key) || eventSourceColumns_.contains(std::string(rule.column))) {
                return false;
            }
            if (Has(row.values, rule.key)) report_.feedSettingsLeftOut = true;
            return true;
        });
        TableHelpers::EventSources sources(databaseHelper_);
        const KeyValueTable stored =
            sources.GetSourceByName(transaction_, TextOf(row.values, "name"));
        if (stored.empty()) {
            sources.AddSource(transaction_, ColumnsFrom(row.values, rules));
            ++Group().added;
            return;
        }
        AlreadyThere(Group(), row.Slug(), DifferentKeys(stored, row.values, rules));
    }

    void Series(const RegistryRow& row) {
        const std::vector<KeyRule>& rules = ArrayRuleNamed(kSeriesArray).keys;
        TableHelpers::Series series(databaseHelper_);
        TableHelpers::SeriesCategoryAssignments categories(databaseHelper_);
        TableHelpers::SeriesSceneTagAssignments scenes(databaseHelper_);
        const KeyValueTable stored = series.GetSeriesBySlug(transaction_, row.Slug());
        if (stored.empty()) {
            const int64_t id = series.AddSeries(transaction_, ColumnsFrom(row.values, rules));
            for (const std::string& slug : TextListOf(row.values, "categories")) {
                categories.Assign(transaction_, id, categoryIds_.at(slug));
            }
            AssignScenes(row.values, [&](int64_t scene) { scenes.Assign(transaction_, id, scene); });
            ++Group().added;
            return;
        }
        std::vector<std::string> different = DifferentKeys(stored, row.values, rules);
        CompareSlugs(categories.GetForSeries(transaction_, IdOf(stored)),
                     TableHelpers::kSeriesCategoryAssignmentsCategorySlug, row.values, "categories",
                     different);
        CompareSlugs(scenes.GetForSeries(transaction_, IdOf(stored)),
                     TableHelpers::kSeriesSceneTagAssignmentsSceneTagSlug, row.values, "scene_tags",
                     different);
        AlreadyThere(Group(), row.Slug(), std::move(different));
    }

    void SceneLink(const RegistryRow& row) {
        const std::vector<KeyRule>& rules = ArrayRuleNamed(kSceneLinksArray).keys;
        const std::string scene = TextOf(row.values, "scene");
        const int64_t sceneId = sceneIds_.at(scene);
        const int sortOrder = (sceneLinkCounts_[scene] += kLinkSortStep);
        for (const KeyValueTable& stored : TableHelpers::GuideLinks(databaseHelper_)
                                               .GetLinksForSceneTag(transaction_, sceneId)) {
            if (Column(stored, DbSchema::kGuideLinksUrl) != TextOf(row.values, "url")) continue;
            AlreadyThere(Group(), scene + " " + TextOf(row.values, "url"),
                         DifferentKeys(stored, row.values, rules));
            return;
        }
        AddLink(row.values, rules, DbSchema::kGuideLinksSceneTagId, sceneId, sortOrder);
        ++Group().added;
    }

    void Page(const RegistryPage& page) {
        const std::string slug = page.Text("slug");
        KeyValueTable columns{
            { std::string(DbSchema::kGuidePagesTitle), page.Text("title") },
            { std::string(DbSchema::kGuidePagesSlug), slug },
            { std::string(DbSchema::kGuidePagesSection), page.Text("section") },
            { std::string(DbSchema::kGuidePagesBodyMarkdown), page.frontMatter.body },
            { std::string(DbSchema::kGuidePagesAdult), page.YesNo("adult") ? "true" : "false" },
        };
        if (const std::string date = page.Text("verified_on"); !date.empty()) {
            columns[std::string(DbSchema::kGuidePagesLastVerifiedAtUs)] = NoonInSeattle(date);
        }
        // Left out, AddPage picks it by section.
        if (const std::string tier = page.Text("volatility_tier"); !tier.empty()) {
            columns[std::string(DbSchema::kGuidePagesVolatilityTier)] = tier;
        }

        TableHelpers::GuidePages pages(databaseHelper_);
        TableHelpers::GuidePageSceneTagAssignments scenes(databaseHelper_);
        const std::vector<std::string> sceneTags = page.TextList("scene_tags");
        const KeyValueTable stored = pages.GetPageBySlug(transaction_, slug);
        if (!stored.empty()) {
            std::vector<std::string> different;
            for (const auto& [column, value] : columns) {
                if (Same(Column(stored, column), value)) continue;
                if (column == DbSchema::kGuidePagesBodyMarkdown) different.emplace_back("body");
                else if (column == DbSchema::kGuidePagesLastVerifiedAtUs) different.emplace_back("verified_on");
                else different.push_back(column);
            }
            std::set<std::string> there;
            for (const KeyValueTable& row : scenes.GetForGuidePage(transaction_, IdOf(stored))) {
                there.insert(Column(row, TableHelpers::kGuidePageSceneTagAssignmentsSceneTagSlug));
            }
            if (there != std::set<std::string>(sceneTags.begin(), sceneTags.end())) {
                different.emplace_back("scene_tags");
            }
            AlreadyThere(report_.pages, slug, std::move(different));
            return;
        }

        // The only place a page's state is set: a draft nobody has scheduled.
        columns[std::string(DbSchema::kGuidePagesDraft)] = "true";
        const int64_t id = pages.AddPage(transaction_, columns);
        for (const std::string& scene : sceneTags) {
            scenes.Assign(transaction_, id, sceneIds_.at(scene));
        }
        ++report_.pages.added;
        report_.drafts.push_back({ slug, page.file });
    }

    Transaction& transaction_;
    DatabaseHelper databaseHelper_;
    const RegistryFiles& files_;
    const IdBySlug neighborhoodIds_;
    const IdBySlug sceneIds_;
    const IdBySlug categoryIds_;
    std::set<std::string> eventSourceColumns_;
    IdBySlug venueIds_;  // by the files' slugs
    std::map<std::string, int> sceneLinkCounts_;
    RegistryLoadReport report_;
};

}  // namespace

SampleDataPresent::SampleDataPresent()
    : std::runtime_error("This database holds the sample data, so nothing was loaded. "
                         "Load the registry into a database without it.") {
}

RegistryLoadError::RegistryLoadError(std::vector<RegistryProblem> problems)
    : std::runtime_error(ProblemLines(problems)), problems_(std::move(problems)) {
}

Vocabulary VocabularyFromDatabase(Transaction& transaction) {
    return { SlugsOf(IdsOf(transaction, DbSchema::kNeighborhoodsTable)),
             SlugsOf(IdsOf(transaction, DbSchema::kSceneTagsTable)),
             SlugsOf(IdsOf(transaction, DbSchema::kCategoriesTable)) };
}

RegistryLoadReport LoadRegistry(
    Transaction& transaction, DatabaseHelper databaseHelper, const RegistryFiles& files) {
    if (HasSampleData(transaction)) throw SampleDataPresent();
    std::vector<RegistryProblem> problems =
        CheckVocabulary(files, VocabularyFromDatabase(transaction));
    if (!problems.empty()) throw RegistryLoadError(std::move(problems));

    transaction.RunSqlStatement("SAVEPOINT load_registry");
    try {
        RegistryLoadReport report = Loader(transaction, databaseHelper, files).Run();
        transaction.RunSqlStatement("RELEASE SAVEPOINT load_registry");
        return report;
    } catch (...) {
        transaction.RunSqlStatement("ROLLBACK TO SAVEPOINT load_registry");
        throw;
    }
}

}  // namespace Registry
