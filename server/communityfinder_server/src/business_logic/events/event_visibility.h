#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "business_logic/events/past_event_settings.h"
#include "sql_util/database_access/database_helper.h"
#include "sql_util/table_helpers/adult_visibility.h"
#include "util/secrets/secrets_helper.h"

namespace Events {

// EV7 — the one rule for whether an event or a series may appear somewhere
// public. Anything new that shows events (a list, a feed, an email, a sitemap, a
// share card) asks EventMayAppear or SeriesMayAppear, or reads through
// EventHelper with the visibility AdultVisibilityFor picks. It never tests
// `adult` or the status itself.

using TableHelpers::AdultVisibility;

enum class EventPlace {
    kList,          // the lists, the calendar, the strips and the series index
    kOwnPage,       // its own page and its own calendar file, opened by a link
    kCalendarFeed,  // the subscription feed, which is never signed in
    kNewsletter,
    kSitemap,
    kShareCard,     // the page head, structured data and link previews
};

// What the rule needs to know about an event. `adult` is the combined value:
// the event's own flag or its series'.
struct EventFacts {
    std::string status;
    int64_t startsAtUs = 0;
    std::optional<int64_t> endsAtUs;
    bool adult = false;
};

struct SeriesFacts {
    std::string status;  // the freshness status
    bool adult = false;
};

// Who is looking. The default is a signed-out visitor.
struct EventViewer {
    // A signed-in member who turned 18+ events on.
    bool showsAdultEvents = false;
};

struct EventVisibilitySettings {
    bool adultEventsListed = false;  // the administrators' switch
    int64_t pastEventVisibleDays = kArchivedEventsVisibleDaysRange.defaultValue;
    int64_t nowUs = 0;
    // For the newsletter's own setting: 18+ events go in only when it asks.
    bool newsletterIncludesAdult = false;
};

// What `place` does with 18+ events for this viewer. With the switch off it's
// kHide everywhere.
AdultVisibility AdultVisibilityFor(
    EventPlace place, const EventViewer& viewer, const EventVisibilitySettings& settings);

// May this event appear here? A public status, inside the past-events window (a
// newsletter takes only events that aren't over), and not hidden for being 18+.
// "Yes" for an 18+ event's own page can still mean "behind the gate":
// AdultVisibilityFor says which.
bool EventMayAppear(const EventFacts& event, EventPlace place, const EventViewer& viewer,
                    const EventVisibilitySettings& settings);

// The same for one event a caller already has a visibility for (EventHelper's
// reads). The switch still wins: off, an 18+ event never appears.
bool EventMayAppear(const EventFacts& event, AdultVisibility visibility,
                    const EventVisibilitySettings& settings);

// The same for a series. A closed or moved one keeps its own page, and leaves
// the lists and the newsletter.
bool SeriesMayAppear(const SeriesFacts& series, EventPlace place, const EventViewer& viewer,
                     const EventVisibilitySettings& settings);
bool SeriesMayAppear(const SeriesFacts& series, AdultVisibility visibility,
                     const EventVisibilitySettings& settings);

// Whether the venue's guide profile is 18+, so a new event there starts as 18+.
// False without a venue or a profile.
bool IsAdultVenue(const DatabaseHelper& databaseHelper, Transaction& transaction,
                  std::optional<int64_t> venueId);

// Whether this row of `events` or `series` is 18+ (an event's own mark or its
// series') while AdultVisibilityFor hides those even on their own pages. For
// whatever names or serves one by its id: its photos, and what a member's own
// reports and claims say. False for a missing row or any other table.
bool IsHiddenAdultListing(const DatabaseHelper& databaseHelper, Secrets::SecretsHelper& secrets,
                          Transaction& transaction, std::string_view tableName, int64_t id);

}  // namespace Events
