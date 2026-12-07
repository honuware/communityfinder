#pragma once

#include <cstdint>
#include <string>

#include <crow.h>

#include "util/json_value.h"

class EndpointAuthHelper;

namespace Endpoints {

// GET /api/curation/record_references/<table>/<id> (AD1 review) — what still
// points at one record, for the admin portal's editors to read before a
// delete: every foreign key cascades, so a delete takes whatever points at the
// record with it. Counted with the server's reach, because a curator can't
// read every table that points at their records. Gated like a delete: 401
// signed out, 403 without write access to the table, 400 for a table the
// schema doesn't have. Responds {"references": [{"table", "column",
// "count"}, …]}, one entry per foreign key that points at the table.
Json::Value GetRecordReferences(
    EndpointAuthHelper& endpointAuthHelper,
    const crow::request& req,
    crow::response& resp,
    const std::string& table,
    int64_t id);

}  // namespace Endpoints
