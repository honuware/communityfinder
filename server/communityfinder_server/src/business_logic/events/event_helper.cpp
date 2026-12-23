#include "business_logic/events/event_helper.h"

#include <algorithm>
#include <map>
#include <set>

#include "business_logic/events/event_ical.h"
#include "db_schema/categories.h"
#include "db_schema/event_category_assignments.h"
#include "db_schema/event_scene_tag_assignments.h"
#include "db_schema/event_sources.h"
#include "db_schema/events.h"
#include "db_schema/neighborhoods.h"
#include "db_schema/scene_tags.h"
#include "db_schema/series.h"
#include "db_schema/series_category_assignments.h"
#include "db_schema/series_scene_tag_assignments.h"
#include "db_schema/venues.h"
#include "util/types.h"

namespace Events {

namespace {

using SlugToId = std::map<std::string, int64_t>;
using IdToSlugs = std::map<int64_t, std::vector<std::string>>;

std::string Column(const KeyValueTable& row, std::string_view column) {
    auto it = row.find(std::string(column));
    return it == row.end() ? std::string() : it->second;
}

// NULL reads back as "", which is "no value" here.
std::optional<int64_t> OptionalIdColumn(const KeyValueTable& row, std::string_view column) {
    std::string value = Column(row, column);
    if (value.empty()) {
        return std::nullopt;
    }
    return std::stoll(value);
}

// slug → id over a vocabulary's GetAll, which is enabled rows only — so a
// disabled slug resolves to nothing, exactly like an unknown one.
SlugToId SlugIds(const KeyValueTableArray& rows, std::string_view idColumn,
                 std::string_view slugColumn) {
    SlugToId ids;
    for (const KeyValueTable& row : rows) {
        ids[Column(row, slugColumn)] = std::stoll(Column(row, idColumn));
    }
    return ids;
}

// owner id → its slugs, in the order the GetFor* query returned them (the
// vocabulary's display order).
IdToSlugs SlugsByOwner(const KeyValueTableArray& rows, std::string_view ownerColumn,
                       std::string_view slugColumn) {
    IdToSlugs slugs;
    for (const KeyValueTable& row : rows) {
        slugs[std::stoll(Column(row, ownerColumn))].push_back(Column(row, slugColumn));
    }
    return slugs;
}

// CM3: id → the photo it shows, from a GetPhotoOwners read. Rows without one
// are left out.
std::map<int64_t, PhotoRef> PhotosById(const KeyValueTableArray& rows, std::string_view idColumn) {
    std::map<int64_t, PhotoRef> photos;
    for (const KeyValueTable& row : rows) {
        std::string table = Column(row, TableHelpers::kPhotoOwnerTable);
        if (table.empty()) {
            continue;
        }
        photos[std::stoll(Column(row, idColumn))] =
            PhotoRef{ std::move(table), std::stoll(Column(row, TableHelpers::kPhotoOwnerId)) };
    }
    return photos;
}

std::optional<PhotoRef> FindPhoto(const std::map<int64_t, PhotoRef>& photos, int64_t id) {
    auto it = photos.find(id);
    if (it == photos.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::set<int64_t> IdSet(const KeyValueTableArray& rows, std::string_view idColumn) {
    std::set<int64_t> ids;
    for (const KeyValueTable& row : rows) {
        ids.insert(std::stoll(Column(row, idColumn)));
    }
    return ids;
}

bool IsTrue(const KeyValueTable& row, std::string_view column) {
    return Column(row, column) == "t";
}

bool Contains(const std::vector<std::string>& values, const std::string& value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

int64_t RowEndUs(const KeyValueTable& row) {
    return EventEndUs(std::stoll(Column(row, DbSchema::kEventsStartsAtUs)),
                      OptionalIdColumn(row, DbSchema::kEventsEndsAtUs));
}

// The filters a row can answer by itself, applied before the batch reads.
bool MatchesRowFilters(const KeyValueTable& row, const EventFilters& filters) {
    if (filters.venueId > 0 && OptionalIdColumn(row, DbSchema::kEventsVenueId) != filters.venueId) {
        return false;
    }
    return filters.seriesId <= 0
        || OptionalIdColumn(row, DbSchema::kEventsSeriesId) == filters.seriesId;
}

bool HasEffectiveFilters(const EventFilters& filters) {
    return !filters.neighborhoodSlug.empty() || !filters.categorySlug.empty()
        || !filters.sceneTagSlug.empty();
}

// The rest, which match the resolved, effective values.
bool MatchesEffectiveFilters(const PublicEvent& event, const EventFilters& filters) {
    if (!filters.neighborhoodSlug.empty() && event.neighborhoodSlug != filters.neighborhoodSlug) {
        return false;
    }
    if (!filters.categorySlug.empty() && !Contains(event.categorySlugs, filters.categorySlug)) {
        return false;
    }
    return filters.sceneTagSlug.empty() || Contains(event.sceneTagSlugs, filters.sceneTagSlug);
}

// The past-events list assembles its candidates this many at a time, so an
// early page doesn't resolve the whole window.
constexpr size_t kPastEventsAssembleBatch = 100;

// Where a venue is, as the public shapes show it.
struct Place {
    std::string venueName;
    std::string venueAddress;      // FormatVenueAddress of its parts
    std::string neighborhoodSlug;  // empty when unset or the neighborhood is disabled
};
using PlacesById = std::map<int64_t, Place>;

// Venue id → place, in two queries: the venues by id, then the (enabled)
// neighborhood list. Unknown ids are left out.
PlacesById LookupPlaces(Transaction& transaction, const TableHelpers::Venues& venues,
                        const TableHelpers::Neighborhoods& neighborhoods,
                        const std::vector<int64_t>& venueIds) {
    PlacesById places;
    if (venueIds.empty()) {
        return places;
    }
    std::map<int64_t, std::string> neighborhoodSlugs;
    for (const KeyValueTable& neighborhood : neighborhoods.GetAll(transaction)) {
        neighborhoodSlugs[std::stoll(Column(neighborhood, DbSchema::kNeighborhoodsId))] =
            Column(neighborhood, DbSchema::kNeighborhoodsSlug);
    }
    for (const KeyValueTable& venue : venues.GetVenuesByIds(transaction, venueIds)) {
        Place& place = places[std::stoll(Column(venue, DbSchema::kVenuesId))];
        place.venueName = Column(venue, DbSchema::kVenuesName);
        place.venueAddress = FormatVenueAddress(
            Column(venue, DbSchema::kVenuesAddress), Column(venue, DbSchema::kVenuesCity),
            Column(venue, DbSchema::kVenuesState), Column(venue, DbSchema::kVenuesZip));
        if (auto neighborhoodId = OptionalIdColumn(venue, DbSchema::kVenuesNeighborhoodId)) {
            auto slugIt = neighborhoodSlugs.find(*neighborhoodId);
            if (slugIt != neighborhoodSlugs.end()) place.neighborhoodSlug = slugIt->second;
        }
    }
    return places;
}

// The item's stated assignments for one axis, resolved against the enabled
// vocabulary. Unresolvable slugs are dropped and reported, not fatal.
struct StatedAssignments {
    bool stated = false;
    std::set<int64_t> ids;
    std::vector<std::string> ignoredSlugs;
};

StatedAssignments ResolveSlugs(const std::optional<std::vector<std::string>>& slugs,
                               const SlugToId& known) {
    StatedAssignments resolved;
    if (!slugs) {
        return resolved;
    }
    resolved.stated = true;
    for (const std::string& slug : *slugs) {
        auto it = known.find(slug);
        if (it == known.end()) {
            resolved.ignoredSlugs.push_back(slug);
        } else {
            resolved.ids.insert(it->second);
        }
    }
    return resolved;
}

// Pass 1's output for one item: everything resolved, nothing written yet.
struct PreparedItem {
    std::optional<int64_t> sourceVenueId;
    bool sourceDefaultAdult = false;
    bool statesSeries = false;
    std::optional<int64_t> seriesId;  // meaningful only when statesSeries
    StatedAssignments categories;
    StatedAssignments sceneTags;
    std::string ignoredSeriesSlug;
};

// Makes the event's own assignments on one axis exactly `wanted`.
template <class AssignmentHelper>
void ReplaceAssignments(Transaction& transaction, AssignmentHelper& helper, int64_t eventId,
                        const std::set<int64_t>& current, const std::set<int64_t>& wanted) {
    for (int64_t id : current) {
        if (wanted.count(id) == 0) {
            helper.Remove(transaction, eventId, id);
        }
    }
    for (int64_t id : wanted) {
        if (current.count(id) == 0) {
            helper.Assign(transaction, eventId, id);
        }
    }
}

}  // namespace

const std::vector<std::string_view>& PublicEventStatuses() {
    static const std::vector<std::string_view> statuses = {
        DbSchema::kEventsStatusApproved, DbSchema::kEventsStatusArchived };
    return statuses;
}

bool IsPublicEventStatus(std::string_view status) {
    return std::find(PublicEventStatuses().begin(), PublicEventStatuses().end(), status)
        != PublicEventStatuses().end();
}

int64_t EventEndUs(int64_t startsAtUs, std::optional<int64_t> endsAtUs) {
    return endsAtUs.value_or(startsAtUs + kICalDefaultDurationUs);
}

int64_t PastEventCutoffUs(int64_t nowUs, int64_t pastEventVisibleDays) {
    return nowUs - pastEventVisibleDays * kUsPerDay;
}

bool IsPublicEvent(std::string_view status, int64_t startsAtUs,
                   std::optional<int64_t> endsAtUs, int64_t nowUs,
                   int64_t pastEventVisibleDays) {
    return IsPublicEventStatus(status)
        && EventEndUs(startsAtUs, endsAtUs) >= PastEventCutoffUs(nowUs, pastEventVisibleDays);
}

UpcomingWindow ClampUpcomingWindow(int64_t nowUs, int64_t fromUs, int64_t toUs,
                                   int64_t pastEventVisibleDays) {
    const int64_t earliestUs =
        nowUs - std::max(kUpcomingLookBackDays, pastEventVisibleDays) * kUsPerDay;
    UpcomingWindow window;
    window.fromUs = fromUs > 0 ? std::max(fromUs, earliestUs) : nowUs;
    window.toUs = toUs > 0 ? toUs : window.fromUs + kUpcomingDefaultWindowDays * kUsPerDay;
    window.toUs = std::min(window.toUs, window.fromUs + kUpcomingMaxWindowDays * kUsPerDay);
    // A backwards request is an empty window, not an error.
    window.toUs = std::max(window.toUs, window.fromUs);
    return window;
}

std::string FormatVenueAddress(std::string_view street, std::string_view city,
                               std::string_view state, std::string_view zip) {
    std::string stateZip(state);
    if (!stateZip.empty() && !zip.empty()) {
        stateZip += " ";
    }
    stateZip += zip;

    std::string line;
    for (std::string_view part : { street, city, std::string_view(stateZip) }) {
        if (part.empty()) {
            continue;
        }
        if (!line.empty()) {
            line += ", ";
        }
        line += part;
    }
    return line;
}

EventHelper::EventHelper(
    DatabaseHelper databaseHelper, int64_t pastEventVisibleDays, bool adultEventsListed)
    : databaseHelper_(databaseHelper),
      pastEventVisibleDays_(pastEventVisibleDays),
      adultEventsListed_(adultEventsListed),
      categories_(databaseHelper),
      sceneTags_(databaseHelper),
      neighborhoods_(databaseHelper),
      venues_(databaseHelper),
      eventSources_(databaseHelper),
      series_(databaseHelper),
      events_(databaseHelper),
      eventCategories_(databaseHelper),
      eventSceneTags_(databaseHelper),
      seriesCategories_(databaseHelper),
      seriesSceneTags_(databaseHelper),
      gallery_(databaseHelper) {
}

EventHelper MakePublicEventHelper(
    DatabaseHelper databaseHelper, Secrets::SecretsHelper& secrets, Transaction& transaction) {
    return EventHelper(
        databaseHelper, LoadPastEventSettings(secrets, transaction).archivedEventsVisibleDays,
        LoadAdultEventSettings(secrets, transaction).listed);
}

EventVisibilitySettings EventHelper::VisibilitySettings(Transaction& transaction) const {
    EventVisibilitySettings settings;
    settings.adultEventsListed = adultEventsListed_;
    settings.pastEventVisibleDays = pastEventVisibleDays_;
    settings.nowUs = NowUs(transaction);
    return settings;
}

AdultVisibility EventHelper::Allowed(AdultVisibility visibility) const {
    return adultEventsListed_ ? visibility : AdultVisibility::kHide;
}

bool EventHelper::HidesAMatch(Transaction& transaction, const KeyValueTableArray& shown,
                              const KeyValueTableArray& all, const EventFilters& filters) {
    const std::set<int64_t> shownIds = IdSet(shown, DbSchema::kEventsId);
    KeyValueTableArray hidden;
    for (const KeyValueTable& row : all) {
        if (shownIds.count(std::stoll(Column(row, DbSchema::kEventsId))) == 0
            && MatchesRowFilters(row, filters)) {
            hidden.push_back(row);
        }
    }
    if (hidden.empty() || !HasEffectiveFilters(filters)) {
        return !hidden.empty();
    }
    const std::vector<PublicEvent> events = AssemblePublicEvents(transaction, hidden);
    return std::any_of(events.begin(), events.end(), [&](const PublicEvent& event) {
        return MatchesEffectiveFilters(event, filters);
    });
}

int64_t EventHelper::NowUs(Transaction& transaction) const {
    return std::stoll(transaction.RunSqlStatementReturningOneValue("SELECT now_us()"));
}

IngestResult EventHelper::IngestEvents(
    Transaction& transaction, const std::vector<IngestItem>& items) {
    IngestResult result;
    const SlugToId categoryIds = SlugIds(
        categories_.GetAll(transaction), DbSchema::kCategoriesId, DbSchema::kCategoriesSlug);
    const SlugToId sceneTagIds = SlugIds(
        sceneTags_.GetAll(transaction), DbSchema::kSceneTagsId, DbSchema::kSceneTagsSlug);

    // Pass 1 — validate and resolve every item before writing any.
    std::vector<PreparedItem> prepared(items.size());
    for (size_t index = 0; index < items.size(); ++index) {
        const IngestItem& item = items[index];
        PreparedItem& ready = prepared[index];
        auto fail = [&](std::string_view errorCode) {
            result.errorCode = std::string(errorCode);
            result.errorItemIndex = static_cast<int64_t>(index);
            return result;
        };

        KeyValueTable source = item.sourceId > 0
            ? eventSources_.GetSource(transaction, item.sourceId) : KeyValueTable();
        if (source.empty()) return fail(kEventErrorSourceNotFound);
        if (item.externalKey.empty()) return fail(kEventErrorMissingExternalKey);
        if (item.title.empty()) return fail(kEventErrorMissingTitle);
        if (item.startsAtUs <= 0) return fail(kEventErrorMissingStart);
        if (item.endsAtUs && *item.endsAtUs < item.startsAtUs) {
            return fail(kEventErrorEndBeforeStart);
        }
        if (item.venueId && (*item.venueId <= 0
                             || venues_.GetVenue(transaction, *item.venueId).empty())) {
            return fail(kEventErrorVenueNotFound);
        }

        ready.sourceVenueId = OptionalIdColumn(source, DbSchema::kEventSourcesVenueId);
        ready.sourceDefaultAdult = IsTrue(source, DbSchema::kEventSourcesDefaultAdult);
        if (item.seriesSlug) {
            if (item.seriesSlug->empty()) {
                ready.statesSeries = true;  // stated: no series
            } else {
                KeyValueTable seriesRow = series_.GetSeriesBySlug(transaction, *item.seriesSlug);
                if (seriesRow.empty()) {
                    ready.ignoredSeriesSlug = *item.seriesSlug;
                } else {
                    ready.statesSeries = true;
                    ready.seriesId = std::stoll(Column(seriesRow, DbSchema::kSeriesId));
                }
            }
        }
        ready.categories = ResolveSlugs(item.categorySlugs, categoryIds);
        ready.sceneTags = ResolveSlugs(item.sceneTagSlugs, sceneTagIds);
    }

    // Pass 2 — upsert.
    result.items.reserve(items.size());
    for (size_t index = 0; index < items.size(); ++index) {
        const IngestItem& item = items[index];
        const PreparedItem& ready = prepared[index];
        IngestItemResult itemResult;
        itemResult.ignoredCategorySlugs = ready.categories.ignoredSlugs;
        itemResult.ignoredSceneTagSlugs = ready.sceneTags.ignoredSlugs;
        itemResult.ignoredSeriesSlug = ready.ignoredSeriesSlug;

        KeyValueTable existing = events_.GetEventBySourceAndExternalKey(
            transaction, item.sourceId, item.externalKey);

        if (existing.empty()) {
            KeyValueTable values = {
                { std::string(DbSchema::kEventsTitle), item.title },
                { std::string(DbSchema::kEventsStartsAtUs), StringFromInt(item.startsAtUs) },
                { std::string(DbSchema::kEventsSourceId), StringFromInt(item.sourceId) },
                { std::string(DbSchema::kEventsExternalKey), item.externalKey },
                { std::string(DbSchema::kEventsOrigin), std::string(DbSchema::kEventsOriginScanned) },
                { std::string(DbSchema::kEventsStatus), std::string(DbSchema::kEventsStatusPending) },
            };
            if (item.endsAtUs) {
                values[std::string(DbSchema::kEventsEndsAtUs)] = StringFromInt(*item.endsAtUs);
            }
            if (item.description) values[std::string(DbSchema::kEventsDescription)] = *item.description;
            if (item.url) values[std::string(DbSchema::kEventsUrl)] = *item.url;
            if (item.costText) values[std::string(DbSchema::kEventsCostText)] = *item.costText;
            if (item.locationText) {
                values[std::string(DbSchema::kEventsLocationText)] = *item.locationText;
            }
            std::optional<int64_t> venueId = item.venueId ? item.venueId : ready.sourceVenueId;
            if (venueId) values[std::string(DbSchema::kEventsVenueId)] = StringFromInt(*venueId);
            // EV7: only here, on creation. The updates below never touch it.
            const bool adult = item.adult.value_or(
                ready.sourceDefaultAdult || IsAdultVenue(databaseHelper_, transaction, venueId));
            values[std::string(DbSchema::kEventsAdult)] = adult ? "true" : "false";
            if (ready.statesSeries && ready.seriesId) {
                values[std::string(DbSchema::kEventsSeriesId)] = StringFromInt(*ready.seriesId);
            }

            itemResult.eventId = events_.AddEvent(transaction, values);
            ReplaceAssignments(transaction, eventCategories_, itemResult.eventId, {},
                               ready.categories.ids);
            ReplaceAssignments(transaction, eventSceneTags_, itemResult.eventId, {},
                               ready.sceneTags.ids);
            itemResult.outcome = std::string(kIngestOutcomeCreated);
            result.items.push_back(std::move(itemResult));
            continue;
        }

        itemResult.eventId = std::stoll(Column(existing, DbSchema::kEventsId));
        const std::string status = Column(existing, DbSchema::kEventsStatus);
        if (status == DbSchema::kEventsStatusRejected) {
            itemResult.outcome = std::string(kIngestOutcomeRejectedKept);
            result.items.push_back(std::move(itemResult));
            continue;
        }
        if (status == DbSchema::kEventsStatusArchived) {
            itemResult.outcome = std::string(kIngestOutcomeArchivedKept);
            result.items.push_back(std::move(itemResult));
            continue;
        }

        KeyValueTable updates;
        bool majorChange = false;
        auto setIfChanged = [&](std::string_view column, const std::string& value, bool major) {
            if (Column(existing, column) != value) {
                updates[std::string(column)] = value;
                majorChange = majorChange || major;
            }
        };
        setIfChanged(DbSchema::kEventsTitle, item.title, false);
        setIfChanged(DbSchema::kEventsStartsAtUs, StringFromInt(item.startsAtUs), true);
        if (item.endsAtUs) setIfChanged(DbSchema::kEventsEndsAtUs, StringFromInt(*item.endsAtUs), true);
        if (item.venueId) setIfChanged(DbSchema::kEventsVenueId, StringFromInt(*item.venueId), true);
        if (item.description) setIfChanged(DbSchema::kEventsDescription, *item.description, false);
        if (item.url) setIfChanged(DbSchema::kEventsUrl, *item.url, false);
        if (item.costText) setIfChanged(DbSchema::kEventsCostText, *item.costText, false);
        if (item.locationText) setIfChanged(DbSchema::kEventsLocationText, *item.locationText, false);
        if (ready.statesSeries) {
            std::string seriesValue = ready.seriesId ? StringFromInt(*ready.seriesId) : "";
            if (Column(existing, DbSchema::kEventsSeriesId) != seriesValue) {
                updates[std::string(DbSchema::kEventsSeriesId)] =
                    ready.seriesId ? seriesValue : "NULL";
            }
        }

        std::set<int64_t> currentCategories;
        std::set<int64_t> currentSceneTags;
        bool assignmentsChanged = false;
        if (ready.categories.stated) {
            currentCategories = IdSet(eventCategories_.GetForEvent(transaction, itemResult.eventId),
                                      DbSchema::kEventCategoryAssignmentsCategoryId);
            assignmentsChanged = assignmentsChanged || currentCategories != ready.categories.ids;
        }
        if (ready.sceneTags.stated) {
            currentSceneTags = IdSet(eventSceneTags_.GetForEvent(transaction, itemResult.eventId),
                                     DbSchema::kEventSceneTagAssignmentsSceneTagId);
            assignmentsChanged = assignmentsChanged || currentSceneTags != ready.sceneTags.ids;
        }

        if (updates.empty() && !assignmentsChanged) {
            itemResult.outcome = std::string(kIngestOutcomeUnchanged);
            result.items.push_back(std::move(itemResult));
            continue;
        }

        // A moved date or venue on a public event goes back past a human first:
        // a silently moved date could strand someone at the wrong bar.
        const bool revert = majorChange && status == DbSchema::kEventsStatusApproved;
        if (revert) {
            updates[std::string(DbSchema::kEventsStatus)] = std::string(DbSchema::kEventsStatusPending);
            updates[std::string(DbSchema::kEventsReviewNotes)] = std::string(kReviewNoteChangedByRescan);
        }
        // Always through UpdateEvent, so an assignment-only change still bumps updated_us.
        events_.UpdateEvent(transaction, itemResult.eventId, updates);
        if (ready.categories.stated) {
            ReplaceAssignments(transaction, eventCategories_, itemResult.eventId,
                               currentCategories, ready.categories.ids);
        }
        if (ready.sceneTags.stated) {
            ReplaceAssignments(transaction, eventSceneTags_, itemResult.eventId,
                               currentSceneTags, ready.sceneTags.ids);
        }
        itemResult.outcome = std::string(revert ? kIngestOutcomeRevertedToPending
                                                : kIngestOutcomeUpdated);
        result.items.push_back(std::move(itemResult));
    }

    result.ok = true;
    return result;
}

ReviewResult EventHelper::ReviewEvent(
    Transaction& transaction,
    int64_t eventId,
    ReviewAction action,
    int64_t reviewerPersonId,
    std::string_view notes) {
    ReviewResult result;
    KeyValueTable event = events_.GetEvent(transaction, eventId);
    if (event.empty()) {
        result.errorCode = std::string(kEventErrorNotFound);
        return result;
    }

    const std::string current = Column(event, DbSchema::kEventsStatus);
    const std::string target(action == ReviewAction::Approve ? DbSchema::kEventsStatusApproved
                                                             : DbSchema::kEventsStatusRejected);
    const bool allowed = current == DbSchema::kEventsStatusPending
        || (current == DbSchema::kEventsStatusApproved && target == DbSchema::kEventsStatusRejected)
        || (current == DbSchema::kEventsStatusRejected && target == DbSchema::kEventsStatusApproved);
    if (!allowed) {
        result.errorCode = std::string(kEventErrorInvalidTransition);
        result.status = current;
        return result;
    }

    events_.UpdateEvent(transaction, eventId, {
        { std::string(DbSchema::kEventsStatus), target },
        { std::string(DbSchema::kEventsReviewedByPersonId), StringFromInt(reviewerPersonId) },
        { std::string(DbSchema::kEventsReviewedUs), std::string(DbSchema::kDatabaseInfoDefaultNow) },
        { std::string(DbSchema::kEventsReviewNotes), std::string(notes) },
    });
    result.ok = true;
    result.status = target;
    return result;
}

UpcomingEvents EventHelper::GetUpcomingPublic(
    Transaction& transaction, const UpcomingQuery& query, AdultVisibility visibility) {
    return ReadUpcoming(transaction, query, Allowed(visibility));
}

UpcomingEvents EventHelper::ReadUpcoming(
    Transaction& transaction, const UpcomingQuery& query, AdultVisibility visibility) {
    UpcomingEvents result;
    const int64_t nowUs = NowUs(transaction);
    result.window = ClampUpcomingWindow(nowUs, query.fromUs, query.toUs, pastEventVisibleDays_);
    if (result.window.toUs <= result.window.fromUs) {
        return result;
    }

    // The single-column checks first, so the batch reads in
    // AssemblePublicEvents only cover events that can still be returned. A
    // window reaching into the past can start before the cutoff, and anything
    // that ended before it is hidden.
    const int64_t cutoffUs =
        query.notOver ? nowUs : PastEventCutoffUs(nowUs, pastEventVisibleDays_);
    auto read = [&](AdultVisibility rowVisibility) {
        KeyValueTableArray rows;
        for (KeyValueTable& row : events_.GetEventsStartingBetween(
                 transaction, result.window.fromUs, result.window.toUs,
                 PublicEventStatuses(), rowVisibility)) {
            if (RowEndUs(row) >= cutoffUs && MatchesRowFilters(row, query)) {
                rows.push_back(std::move(row));
            }
        }
        return rows;
    };
    const KeyValueTableArray candidates = read(visibility);
    if (adultEventsListed_ && !TableHelpers::ListsAdult(visibility)) {
        result.adultHidden =
            HidesAMatch(transaction, candidates, read(AdultVisibility::kInclude), query);
    }

    for (PublicEvent& event : AssemblePublicEvents(transaction, candidates)) {
        if (MatchesEffectiveFilters(event, query)) {
            result.events.push_back(std::move(event));
        }
    }
    return result;
}

PastEvents EventHelper::GetPastPublic(
    Transaction& transaction, const PastQuery& query, AdultVisibility visibility) {
    PastEvents result;
    visibility = Allowed(visibility);
    const int64_t nowUs = NowUs(transaction);
    result.sinceUs = PastEventCutoffUs(nowUs, pastEventVisibleDays_);
    const size_t limit = static_cast<size_t>(std::clamp<int64_t>(
        query.limit > 0 ? query.limit : kPastEventsDefaultPageSize, 1, kPastEventsMaxPageSize));
    const int64_t offset = std::max<int64_t>(query.offset, 0);

    auto read = [&](AdultVisibility rowVisibility) {
        KeyValueTableArray rows;
        for (KeyValueTable& row : events_.GetStartedBeforeEndingSince(
                 transaction, nowUs, result.sinceUs, kICalDefaultDurationUs,
                 PublicEventStatuses(), rowVisibility)) {
            if (MatchesRowFilters(row, query)) {
                rows.push_back(std::move(row));
            }
        }
        return rows;
    };
    const KeyValueTableArray candidates = read(visibility);
    if (adultEventsListed_ && !TableHelpers::ListsAdult(visibility)) {
        result.adultHidden =
            HidesAMatch(transaction, candidates, read(AdultVisibility::kInclude), query);
    }

    // Without the effective filters every candidate matches, so the page can
    // start at the offset; with them, the skipped matches have to be found.
    size_t next = 0;
    int64_t toSkip = offset;
    if (!HasEffectiveFilters(query)) {
        next = static_cast<size_t>(std::min<int64_t>(offset, static_cast<int64_t>(candidates.size())));
        toSkip = 0;
    }
    while (next < candidates.size()) {
        const size_t end = std::min(candidates.size(), next + kPastEventsAssembleBatch);
        KeyValueTableArray batch(candidates.begin() + static_cast<std::ptrdiff_t>(next),
                                 candidates.begin() + static_cast<std::ptrdiff_t>(end));
        next = end;
        for (PublicEvent& event : AssemblePublicEvents(transaction, batch)) {
            if (!MatchesEffectiveFilters(event, query)) {
                continue;
            }
            if (toSkip > 0) {
                --toSkip;
                continue;
            }
            if (result.events.size() == limit) {
                result.hasMore = true;
                return result;
            }
            result.events.push_back(std::move(event));
        }
    }
    return result;
}

// The feed rides GetUpcomingPublic, so the clamp must allow its whole window.
static_assert(kFeedLookBackDays <= kUpcomingLookBackDays);
static_assert(kFeedLookBackDays + kFeedWindowDays <= kUpcomingMaxWindowDays);

UpcomingEvents EventHelper::GetFeedEvents(Transaction& transaction, UpcomingQuery filters) {
    const int64_t nowUs = NowUs(transaction);
    filters.fromUs = nowUs - kFeedLookBackDays * kUsPerDay;
    filters.toUs = nowUs + kFeedWindowDays * kUsPerDay;
    return GetUpcomingPublic(
        transaction, filters,
        AdultVisibilityFor(EventPlace::kCalendarFeed, {}, VisibilitySettings(transaction)));
}

std::vector<std::string> EventHelper::GetFeedFilterNames(
    Transaction& transaction, const UpcomingQuery& filters) {
    std::vector<std::string> names;
    auto add = [&](const std::string& given, const KeyValueTable& row, std::string_view nameColumn) {
        std::string name = Column(row, nameColumn);
        names.push_back(name.empty() ? given : name);
    };
    if (!filters.categorySlug.empty()) {
        add(filters.categorySlug, categories_.GetBySlug(transaction, filters.categorySlug),
            DbSchema::kCategoriesDisplayName);
    }
    if (!filters.sceneTagSlug.empty()) {
        add(filters.sceneTagSlug, sceneTags_.GetBySlug(transaction, filters.sceneTagSlug),
            DbSchema::kSceneTagsDisplayName);
    }
    if (!filters.neighborhoodSlug.empty()) {
        add(filters.neighborhoodSlug, neighborhoods_.GetBySlug(transaction, filters.neighborhoodSlug),
            DbSchema::kNeighborhoodsDisplayName);
    }
    if (filters.seriesId > 0) {
        const KeyValueTable series = series_.GetSeries(transaction, filters.seriesId);
        const bool named = SeriesMayAppear(
            { Column(series, DbSchema::kSeriesStatus), IsTrue(series, DbSchema::kSeriesAdult) },
            EventPlace::kCalendarFeed, {}, VisibilitySettings(transaction));
        add(StringFromInt(filters.seriesId), named ? series : KeyValueTable(),
            DbSchema::kSeriesTitle);
    }
    return names;
}

std::optional<EventDetail> EventHelper::GetEventDetail(
    Transaction& transaction, int64_t eventId, AdultVisibility visibility) {
    KeyValueTable row = events_.GetEvent(transaction, eventId);
    if (row.empty()) {
        return std::nullopt;
    }
    EventDetail detail;
    detail.status = Column(row, DbSchema::kEventsStatus);
    detail.reviewNotes = Column(row, DbSchema::kEventsReviewNotes);
    detail.event = std::move(AssemblePublicEvents(transaction, { row }).front());
    detail.isPublic = EventMayAppear(
        { detail.status, detail.event.startsAtUs, detail.event.endsAtUs, detail.event.adult },
        visibility, VisibilitySettings(transaction));
    detail.gated =
        detail.isPublic && detail.event.adult && visibility == AdultVisibility::kGate;
    detail.gallery = gallery_.GetEventGallery(transaction, eventId);
    if (detail.gallery.empty() && detail.event.seriesId) {
        detail.gallery = gallery_.GetSeriesGallery(transaction, *detail.event.seriesId);
    }
    return detail;
}

SeriesIndex EventHelper::GetActiveSeries(Transaction& transaction, AdultVisibility visibility) {
    visibility = Allowed(visibility);
    const KeyValueTableArray rows = series_.GetActiveSeries(transaction, visibility);
    SeriesIndex index;
    index.series = AssemblePublicSeries(transaction, rows);
    index.adultHidden = adultEventsListed_ && !TableHelpers::ListsAdult(visibility)
        && series_.GetActiveSeries(transaction, AdultVisibility::kInclude).size() > rows.size();
    return index;
}

std::optional<SeriesDetail> EventHelper::GetSeriesDetail(
    Transaction& transaction, std::string_view slug, AdultVisibility visibility) {
    KeyValueTable row = series_.GetSeriesBySlug(transaction, slug);
    if (row.empty()) {
        return std::nullopt;
    }
    SeriesDetail detail;
    detail.series = std::move(AssemblePublicSeries(transaction, { row }).front());
    UpcomingQuery instances;
    instances.seriesId = detail.series.id;
    detail.isPublic = SeriesMayAppear(
        { detail.series.status, detail.series.adult }, visibility, VisibilitySettings(transaction));
    detail.gated =
        detail.isPublic && detail.series.adult && visibility == AdultVisibility::kGate;
    detail.upcoming = detail.series.adult
        ? ReadUpcoming(transaction, instances, AdultVisibility::kInclude)
        : GetUpcomingPublic(transaction, instances, visibility);
    detail.gallery = gallery_.GetSeriesGallery(transaction, detail.series.id);
    return detail;
}

int64_t ClampCuratorFinderLimit(int64_t limit) {
    if (limit < 1) return kCuratorFinderDefaultLimit;
    return std::min(limit, kCuratorFinderMaxLimit);
}

std::vector<CuratorEventMatch> EventHelper::FindForCurators(
    Transaction& transaction, std::string_view searchText, int64_t limit) {
    const std::string search = StringTrim(searchText);
    const int64_t nowUs = NowUs(transaction);
    const int64_t clamped = ClampCuratorFinderLimit(limit);
    const KeyValueTableArray rows = search.empty()
        ? events_.GetNotEndedBy(transaction, nowUs, kICalDefaultDurationUs, clamped)
        : events_.FindByTitle(transaction, search, nowUs, kICalDefaultDurationUs, clamped);

    std::vector<PublicEvent> assembled = AssemblePublicEvents(transaction, rows);
    std::vector<CuratorEventMatch> matches;
    matches.reserve(rows.size());
    for (size_t i = 0; i < rows.size(); ++i) {
        CuratorEventMatch match;
        match.event = std::move(assembled[i]);
        match.status = Column(rows[i], DbSchema::kEventsStatus);
        matches.push_back(std::move(match));
    }
    return matches;
}

std::vector<PublicSeries> EventHelper::AssemblePublicSeries(
    Transaction& transaction, const KeyValueTableArray& rows) {
    if (rows.empty()) {
        return {};
    }
    std::vector<int64_t> seriesIds;
    std::set<int64_t> venueIdSet;
    for (const KeyValueTable& row : rows) {
        seriesIds.push_back(std::stoll(Column(row, DbSchema::kSeriesId)));
        if (auto venueId = OptionalIdColumn(row, DbSchema::kSeriesVenueId)) venueIdSet.insert(*venueId);
    }
    const PlacesById places = LookupPlaces(
        transaction, venues_, neighborhoods_, std::vector<int64_t>(venueIdSet.begin(), venueIdSet.end()));
    const IdToSlugs categories = SlugsByOwner(
        seriesCategories_.GetForSeriesIds(transaction, seriesIds),
        DbSchema::kSeriesCategoryAssignmentsSeriesId,
        TableHelpers::kSeriesCategoryAssignmentsCategorySlug);
    const IdToSlugs sceneTags = SlugsByOwner(
        seriesSceneTags_.GetForSeriesIds(transaction, seriesIds),
        DbSchema::kSeriesSceneTagAssignmentsSeriesId,
        TableHelpers::kSeriesSceneTagAssignmentsSceneTagSlug);
    const std::map<int64_t, PhotoRef> photos =
        PhotosById(series_.GetPhotoOwners(transaction, seriesIds), DbSchema::kSeriesId);

    std::vector<PublicSeries> result;
    result.reserve(rows.size());
    for (const KeyValueTable& row : rows) {
        PublicSeries series;
        series.id = std::stoll(Column(row, DbSchema::kSeriesId));
        series.title = Column(row, DbSchema::kSeriesTitle);
        series.slug = Column(row, DbSchema::kSeriesSlug);
        series.description = Column(row, DbSchema::kSeriesDescription);
        series.cadenceText = Column(row, DbSchema::kSeriesCadenceText);
        series.url = Column(row, DbSchema::kSeriesUrl);
        series.venueId = OptionalIdColumn(row, DbSchema::kSeriesVenueId);
        series.status = Column(row, DbSchema::kSeriesStatus);
        series.lastVerifiedAtUs = OptionalIdColumn(row, DbSchema::kSeriesLastVerifiedAtUs);
        if (series.venueId) {
            auto placeIt = places.find(*series.venueId);
            if (placeIt != places.end()) {
                series.venueName = placeIt->second.venueName;
                series.neighborhoodSlug = placeIt->second.neighborhoodSlug;
            }
        }
        auto categoryIt = categories.find(series.id);
        if (categoryIt != categories.end()) series.categorySlugs = categoryIt->second;
        auto sceneTagIt = sceneTags.find(series.id);
        if (sceneTagIt != sceneTags.end()) series.sceneTagSlugs = sceneTagIt->second;
        series.photo = FindPhoto(photos, series.id);
        series.video = StoredVideoLink(Column(row, DbSchema::kSeriesVideoUrl));
        series.adult = IsTrue(row, DbSchema::kSeriesAdult);
        result.push_back(std::move(series));
    }
    return result;
}

std::vector<PublicEvent> EventHelper::AssemblePublicEvents(
    Transaction& transaction, const KeyValueTableArray& rows) {
    if (rows.empty()) {
        return {};
    }
    std::vector<int64_t> eventIds;
    std::set<int64_t> venueIdSet;
    std::set<int64_t> seriesIdSet;
    for (const KeyValueTable& row : rows) {
        eventIds.push_back(std::stoll(Column(row, DbSchema::kEventsId)));
        if (auto venueId = OptionalIdColumn(row, DbSchema::kEventsVenueId)) venueIdSet.insert(*venueId);
        if (auto seriesId = OptionalIdColumn(row, DbSchema::kEventsSeriesId)) seriesIdSet.insert(*seriesId);
    }
    const std::vector<int64_t> seriesIds(seriesIdSet.begin(), seriesIdSet.end());

    const PlacesById places = LookupPlaces(
        transaction, venues_, neighborhoods_, std::vector<int64_t>(venueIdSet.begin(), venueIdSet.end()));
    std::map<int64_t, KeyValueTable> seriesById;
    for (KeyValueTable& seriesRow : series_.GetSeriesByIds(transaction, seriesIds)) {
        int64_t id = std::stoll(Column(seriesRow, DbSchema::kSeriesId));
        seriesById[id] = std::move(seriesRow);
    }
    const IdToSlugs ownCategories = SlugsByOwner(
        eventCategories_.GetForEvents(transaction, eventIds),
        DbSchema::kEventCategoryAssignmentsEventId,
        TableHelpers::kEventCategoryAssignmentsCategorySlug);
    const IdToSlugs ownSceneTags = SlugsByOwner(
        eventSceneTags_.GetForEvents(transaction, eventIds),
        DbSchema::kEventSceneTagAssignmentsEventId,
        TableHelpers::kEventSceneTagAssignmentsSceneTagSlug);
    const IdToSlugs seriesCategories = SlugsByOwner(
        seriesCategories_.GetForSeriesIds(transaction, seriesIds),
        DbSchema::kSeriesCategoryAssignmentsSeriesId,
        TableHelpers::kSeriesCategoryAssignmentsCategorySlug);
    const IdToSlugs seriesSceneTags = SlugsByOwner(
        seriesSceneTags_.GetForSeriesIds(transaction, seriesIds),
        DbSchema::kSeriesSceneTagAssignmentsSeriesId,
        TableHelpers::kSeriesSceneTagAssignmentsSceneTagSlug);
    const std::map<int64_t, PhotoRef> photos =
        PhotosById(events_.GetPhotoOwners(transaction, eventIds), DbSchema::kEventsId);

    // The inheritance pin, per axis: the event's own set when it has one,
    // otherwise its series'.
    auto effective = [](const IdToSlugs& own, const IdToSlugs& inherited, int64_t eventId,
                        std::optional<int64_t> seriesId) {
        auto ownIt = own.find(eventId);
        if (ownIt != own.end() && !ownIt->second.empty()) return ownIt->second;
        if (seriesId) {
            auto seriesIt = inherited.find(*seriesId);
            if (seriesIt != inherited.end()) return seriesIt->second;
        }
        return std::vector<std::string>();
    };

    std::vector<PublicEvent> events;
    events.reserve(rows.size());
    for (const KeyValueTable& row : rows) {
        PublicEvent event;
        event.id = std::stoll(Column(row, DbSchema::kEventsId));
        event.title = Column(row, DbSchema::kEventsTitle);
        event.description = Column(row, DbSchema::kEventsDescription);
        event.startsAtUs = std::stoll(Column(row, DbSchema::kEventsStartsAtUs));
        event.endsAtUs = OptionalIdColumn(row, DbSchema::kEventsEndsAtUs);
        event.venueId = OptionalIdColumn(row, DbSchema::kEventsVenueId);
        event.locationText = Column(row, DbSchema::kEventsLocationText);
        event.url = Column(row, DbSchema::kEventsUrl);
        event.costText = Column(row, DbSchema::kEventsCostText);
        event.seriesId = OptionalIdColumn(row, DbSchema::kEventsSeriesId);
        event.origin = Column(row, DbSchema::kEventsOrigin);

        if (event.venueId) {
            auto placeIt = places.find(*event.venueId);
            if (placeIt != places.end()) {
                event.venueName = placeIt->second.venueName;
                event.venueAddress = placeIt->second.venueAddress;
                event.neighborhoodSlug = placeIt->second.neighborhoodSlug;
            }
        }
        event.video = StoredVideoLink(Column(row, DbSchema::kEventsVideoUrl));
        event.adult = IsTrue(row, DbSchema::kEventsAdult);
        if (event.seriesId) {
            auto seriesIt = seriesById.find(*event.seriesId);
            if (seriesIt != seriesById.end()) {
                event.seriesSlug = Column(seriesIt->second, DbSchema::kSeriesSlug);
                event.seriesTitle = Column(seriesIt->second, DbSchema::kSeriesTitle);
                event.adult = event.adult || IsTrue(seriesIt->second, DbSchema::kSeriesAdult);
                if (!event.video) {
                    event.video = StoredVideoLink(Column(seriesIt->second, DbSchema::kSeriesVideoUrl));
                }
            }
        }
        event.categorySlugs = effective(ownCategories, seriesCategories, event.id, event.seriesId);
        event.sceneTagSlugs = effective(ownSceneTags, seriesSceneTags, event.id, event.seriesId);
        event.photo = FindPhoto(photos, event.id);
        events.push_back(std::move(event));
    }
    return events;
}

}  // namespace Events
