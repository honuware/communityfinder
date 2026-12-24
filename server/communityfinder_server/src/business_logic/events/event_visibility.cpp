#include "business_logic/events/event_visibility.h"

#include "business_logic/events/adult_event_settings.h"
#include "business_logic/events/event_helper.h"
#include "db_schema/events.h"
#include "db_schema/freshness.h"
#include "db_schema/series.h"
#include "db_schema/venue_profiles.h"
#include "sql_util/table_helpers/events.h"
#include "sql_util/table_helpers/series.h"
#include "sql_util/table_helpers/venue_profiles.h"

namespace Events {

AdultVisibility AdultVisibilityFor(
    EventPlace place, const EventViewer& viewer, const EventVisibilitySettings& settings) {
    if (!settings.adultEventsListed) {
        return AdultVisibility::kHide;
    }
    switch (place) {
    case EventPlace::kList:
        return viewer.showsAdultEvents ? AdultVisibility::kInclude : AdultVisibility::kHide;
    case EventPlace::kOwnPage:
        return viewer.showsAdultEvents ? AdultVisibility::kInclude : AdultVisibility::kGate;
    case EventPlace::kNewsletter:
        return settings.newsletterIncludesAdult ? AdultVisibility::kInclude
                                                : AdultVisibility::kHide;
    case EventPlace::kCalendarFeed:
    case EventPlace::kSitemap:
    case EventPlace::kShareCard:
        break;
    }
    return AdultVisibility::kHide;
}

bool EventMayAppear(const EventFacts& event, EventPlace place, const EventViewer& viewer,
                    const EventVisibilitySettings& settings) {
    if (place == EventPlace::kNewsletter
        && EventEndUs(event.startsAtUs, event.endsAtUs) < settings.nowUs) {
        return false;
    }
    return EventMayAppear(event, AdultVisibilityFor(place, viewer, settings), settings);
}

bool EventMayAppear(const EventFacts& event, AdultVisibility visibility,
                    const EventVisibilitySettings& settings) {
    return IsPublicEvent(event.status, event.startsAtUs, event.endsAtUs, settings.nowUs,
                         settings.pastEventVisibleDays)
        && (!event.adult
            || (settings.adultEventsListed && visibility != AdultVisibility::kHide));
}

bool SeriesMayAppear(const SeriesFacts& series, EventPlace place, const EventViewer& viewer,
                     const EventVisibilitySettings& settings) {
    const bool retired = series.status == DbSchema::kFreshnessStatusClosed
        || series.status == DbSchema::kFreshnessStatusMoved;
    if (retired && (place == EventPlace::kList || place == EventPlace::kNewsletter)) {
        return false;
    }
    return SeriesMayAppear(series, AdultVisibilityFor(place, viewer, settings), settings);
}

bool SeriesMayAppear(const SeriesFacts& series, AdultVisibility visibility,
                     const EventVisibilitySettings& settings) {
    return !series.adult
        || (settings.adultEventsListed && visibility != AdultVisibility::kHide);
}

bool IsAdultVenue(const DatabaseHelper& databaseHelper, Transaction& transaction,
                  std::optional<int64_t> venueId) {
    if (!venueId) {
        return false;
    }
    const KeyValueTable profile =
        TableHelpers::VenueProfiles(databaseHelper).GetProfileByVenueId(transaction, *venueId);
    auto it = profile.find(std::string(DbSchema::kVenueProfilesAdult));
    return it != profile.end() && it->second == "t";
}

bool IsHiddenAdultListing(const DatabaseHelper& databaseHelper, Secrets::SecretsHelper& secrets,
                          Transaction& transaction, std::string_view tableName, int64_t id) {
    bool adult = false;
    std::string seriesId;
    if (tableName == DbSchema::kEventsTable) {
        const KeyValueTable event = TableHelpers::Events(databaseHelper).GetEvent(transaction, id);
        if (event.empty()) {
            return false;
        }
        adult = event.at(std::string(DbSchema::kEventsAdult)) == "t";
        seriesId = event.at(std::string(DbSchema::kEventsSeriesId));  // NULL reads back as ""
    } else if (tableName == DbSchema::kSeriesTable) {
        seriesId = std::to_string(id);
    }
    if (!adult && !seriesId.empty()) {
        const KeyValueTable series =
            TableHelpers::Series(databaseHelper).GetSeries(transaction, std::stoll(seriesId));
        adult = !series.empty() && series.at(std::string(DbSchema::kSeriesAdult)) == "t";
    }
    if (!adult) {
        return false;
    }
    EventVisibilitySettings settings;
    settings.adultEventsListed = LoadAdultEventSettings(secrets, transaction).listed;
    return AdultVisibilityFor(EventPlace::kOwnPage, {}, settings) == AdultVisibility::kHide;
}

}  // namespace Events
