#pragma once

#include <crow.h>

#include "util/json_value.h"

class EndpointAuthHelper;

namespace Endpoints {

// GET /api/events/upcoming?from_us&to_us&category&scene&neighborhood&venue_id&series_id
// &not_over
// (EV1 §5.1) — the public event list. Anonymous. Every parameter is optional;
// an unparseable number counts as absent. Public events starting in the
// clamped window (default now → +42 days, at most 92, `from_us` back one day or
// as far as the past-events window, EV4 §10), in start order; an event over for
// longer than that window never shows. Category and scene filters match the inherited
// (effective) slugs. Responds {"items": […], "from_us", "to_us"} — the window
// actually served, so a calendar can ask for the next one.
// EV7: 18+ ones are listed only for a signed-in member who turned them on;
// `adult_hidden` says that some matching ones were left out. `not_over=1` leaves
// out events that have ended, from the items and from `adult_hidden`.
Json::Value GetUpcomingEvents(
    EndpointAuthHelper& endpointAuthHelper,
    const crow::request& req,
    crow::response& resp);

}  // namespace Endpoints
