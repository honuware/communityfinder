#pragma once

#include <crow.h>

#include "util/json_value.h"

class EndpointAuthHelper;

namespace Endpoints {

// EV7 — GET /api/event_preferences: the signed-in member's own choice about 18+
// events, {"show_adult_events": bool, "available": bool}. `available` is whether
// the site lists 18+ events. 401 signed out.
Json::Value GetEventPreferences(EndpointAuthHelper& endpointAuthHelper,
                                const crow::request& req, crow::response& resp);

// PUT, with {"show_adult_events": bool}: saves it for the caller and nobody else
// (anything else in the body is ignored), and answers as the GET does. Turning
// them on while the site lists none is a 409; turning them off always works.
Json::Value PutEventPreferences(EndpointAuthHelper& endpointAuthHelper,
                                const crow::request& req, crow::response& resp);

}  // namespace Endpoints
