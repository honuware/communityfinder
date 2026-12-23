#pragma once

#include <crow.h>

#include "util/json_value.h"

class EndpointAuthHelper;

namespace Endpoints {

// EV7 — the site's 18+ switch, on Site settings. Administrators only: it decides
// what the whole site shows, so a curator doesn't hold it (403). Both routes
// respond {"adult_events_listed": true|false}.

// GET /api/admin/adult_event_settings
Json::Value GetAdminAdultEventSettings(
    EndpointAuthHelper& endpointAuthHelper,
    const crow::request& req,
    crow::response& resp);

// PUT /api/admin/adult_event_settings — body {"adult_events_listed": true|false}.
// Missing or not a boolean is a 400, and nothing is written.
Json::Value PutAdminAdultEventSettings(
    EndpointAuthHelper& endpointAuthHelper,
    const crow::request& req,
    crow::response& resp);

}  // namespace Endpoints
