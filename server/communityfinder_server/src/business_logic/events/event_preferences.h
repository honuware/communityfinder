#pragma once

#include <cstdint>
#include <optional>

#include "business_logic/auth/session.h"
#include "business_logic/events/event_visibility.h"
#include "sql_util/database_access/database_helper.h"
#include "util/secrets/secrets_helper.h"

namespace Events {

// EV7 — a member's own choice about 18+ events. It's theirs alone: ask only
// about the person who is signed in, and never write who chose what to a log.
struct EventPreferences {
    // They said "I'm 18 or older" and turned 18+ events on.
    bool showAdultEvents = false;
    // Whether the site lists 18+ events, so whether turning them on is offered.
    bool available = false;
};

EventPreferences LoadEventPreferences(
    const DatabaseHelper& databaseHelper, Secrets::SecretsHelper& secrets,
    Transaction& transaction, int64_t personId);

// Saves the choice and returns what's stored now. Turning them on while the site
// lists none is refused (nullopt, nothing saved). Turning them off always works
// and deletes the row.
std::optional<EventPreferences> SaveShowAdultEvents(
    const DatabaseHelper& databaseHelper, Secrets::SecretsHelper& secrets,
    Transaction& transaction, int64_t personId, bool show);

// What an endpoint does with 18+ events at `place` for whoever sent the request:
// AdultVisibilityFor, with the viewer read from their session. Only a signed-in
// member who turned them on, while the site lists them, gets kInclude. Turning
// the site's switch off hides them from members too, and keeps their rows.
AdultVisibility ResolveAdultVisibility(
    const DatabaseHelper& databaseHelper, Transaction& transaction, Auth::Session& session,
    EventPlace place, const EventVisibilitySettings& settings);

}  // namespace Events
