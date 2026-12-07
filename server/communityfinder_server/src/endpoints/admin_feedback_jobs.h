#pragma once

#include <crow.h>

#include "util/json_value.h"

class EndpointAuthHelper;

namespace Endpoints {

// CM1 §4.4 — the feedback queue's two scheduled jobs, gated on
// run_scheduled_jobs like EV4's; the body is ignored.

// POST /api/admin/notify_feedback_queue — every five minutes (pin-down 12):
// tells each worker about new items in their domains at their own pace.
// Responds {"workers", "emails_sent", "emails_failed", "items_told"}.
Json::Value PostAdminNotifyFeedbackQueue(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

// POST /api/admin/purge_old_feedback — daily (pin-down 13): deletes reports
// and tips decided longer ago than the keeping period.
// Responds {"deleted", "keep_days"}.
Json::Value PostAdminPurgeOldFeedback(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

}  // namespace Endpoints
