#pragma once

#include <cstdint>

#include <crow.h>

#include "util/json_value.h"

class EndpointAuthHelper;

namespace Endpoints {

// CM1 §4.1 — reports and tips (Feedback::ReportHelper). The body of both
// POSTs:
//   {"kind", "target_type"?, "target_id"?, "page_path", "page_title",
//    "message"?, "effective_date_us"?, "reply_email"?, "website"?}
// A tip sends no target. `website` is the spam trap: filled in, the answer is
// the same success and nothing is stored. Refusals carry `error_code` and,
// for a field, `field`: 400 for the checks, 401 SIGN_IN_REQUIRED, 403
// EMAIL_NOT_CONFIRMED / NOT_OWNER, 429 RATE_LIMITED.

// POST /api/listing_reports — anyone, signed in or not, and always sent as
// signed out: the route is let past the CSRF guard (a visitor who never
// signed in has no csrft cookie to echo), so it never reads the session, and
// a forged post can do nothing a direct one couldn't. Limited by the client
// IP. 401 SIGN_IN_REQUIRED while signed-out reports are switched off.
// Responds {"sent": true}.
Json::Value PostListingReport(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

// POST /api/listing_reports/mine — the same, sent as the signed-in member (so
// "Your contributions" lists it), through the CSRF check. The owner kinds
// (owner_update, owner_confirmed) come only this way. 401 signed out.
// Responds {"sent": true}.
Json::Value PostMyListingReport(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

// GET /api/listing_reports/policy — public: what the form needs to know.
// {"accepts_signed_out": bool, "message_max_length": int}
Json::Value GetListingReportPolicy(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

// GET /api/listing_reports/mine — "Your contributions": the member's own
// reports and tips, newest first. {"items": [...]}; 401 signed out.
Json::Value GetMyListingReports(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

// PATCH /api/listing_reports/<id> — the sender's edit while it's new:
// {"kind"?, "message", "effective_date_us"?, "reply_email"?}. 404 when it
// isn't theirs; 400 NOT_EDITABLE once decided. Responds with the report.
Json::Value PatchListingReport(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp,
    int64_t reportId);

// DELETE /api/listing_reports/<id> — the sender withdraws it while it's new.
// {"deleted": true}
Json::Value DeleteListingReport(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp,
    int64_t reportId);

}  // namespace Endpoints
