#pragma once

#include <cstdint>

#include <crow.h>

#include "util/json_value.h"

class EndpointAuthHelper;

namespace Endpoints {

// CM1 §4.3 — the curators' queue on /admin/feedback. Each route needs
// manage_events or manage_guide (401 signed out, 403 without either), and the
// helpers show and decide only what the caller's permissions reach
// (pin-down 10): an item outside them is a 404. Admins hold both. Refusals
// carry `error_code` and, for a field, `field`.

// GET /api/admin/feedback/reports?status=&members_only=&limit=&offset=
// Reports and tips, newest first. `status` is new, resolved, dismissed or
// empty for all; `members_only` is true or false; `limit` 1 to 200 (50).
// {"items": [...]}, each with the reply address and the curator's notes.
Json::Value GetAdminFeedbackReports(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

// POST /api/admin/feedback/reports/<id>/resolve — {"outcome": "resolved" |
// "dismissed", "notes"?, "stamp_verified"?, "notify"?}. 400 NOT_EDITABLE once
// decided. Responds {"id", "status", "emailed"}.
Json::Value PostAdminResolveFeedbackReport(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp,
    int64_t reportId);

// POST /api/admin/feedback/reports — a tip added by hand (OQ10):
// {"source": "newsletter" | "email", "message", "reply_email"?}. Responds with
// the tip.
Json::Value PostAdminFeedbackTip(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

// GET /api/admin/feedback/claims?status= — pending, approved, rejected,
// revoked or empty for all. {"items": [...]}, each with the claimant's name
// and email.
Json::Value GetAdminFeedbackClaims(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

// POST /api/admin/feedback/claims/<id>/review — {"decision": "approve" |
// "reject" | "revoke", "notes"?}. The claimant is emailed either way.
// Responds {"id", "status", "emailed"}.
Json::Value PostAdminReviewFeedbackClaim(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp,
    int64_t claimId);

// GET /api/admin/feedback/summary — the dashboard tile:
// {"new_reports", "pending_claims"} in the caller's domains.
Json::Value GetAdminFeedbackSummary(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

// GET and PUT /api/admin/feedback/email_pace — the caller's own pace
// (pin-down 12): {"pace": "every_item" | "hourly" | "daily" | "none"}.
Json::Value GetAdminFeedbackEmailPace(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);
Json::Value PutAdminFeedbackEmailPace(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

// GET and PATCH /api/admin/feedback/settings — site policy (§3.8), so
// admin_portal only. Each number is {"value", "default", "min", "max"} and the
// switch {"value", "default"}, under its config key:
//   feedback_keep_days, feedback_accept_signed_out,
//   feedback_message_max_length, feedback_signed_out_visitor_hourly,
//   feedback_signed_out_site_hourly, feedback_member_hourly
// PATCH takes any of them as plain values; out of range is a 400 with
// `error_code` (…_OUT_OF_RANGE) and `field`, and nothing is saved.
Json::Value GetAdminFeedbackSettings(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);
Json::Value PatchAdminFeedbackSettings(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

}  // namespace Endpoints
