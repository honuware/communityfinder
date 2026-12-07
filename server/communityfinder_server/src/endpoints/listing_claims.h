#pragma once

#include <cstdint>

#include <crow.h>

#include "util/json_value.h"

class EndpointAuthHelper;

namespace Endpoints {

// CM1 §4.2 — "this is mine" (Feedback::ClaimHelper). Every route needs a
// signed-in member (401 otherwise) and keeps the CSRF check. Refusals carry
// `error_code` and, for a field, `field`.

// POST /api/listing_claims — {"target_type", "target_id", "relationship",
// "how_to_verify"?}. 403 EMAIL_NOT_CONFIRMED; 400 BAD_TARGET (only venues,
// organizations, service listings and series), BAD_VALUE, ALREADY_CLAIMED.
// Responds with the claim.
Json::Value PostListingClaim(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

// GET /api/listing_claims/mine — "Listings you manage", newest first, with
// the curator's note. {"items": [...]}
Json::Value GetMyListingClaims(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp);

// PATCH /api/listing_claims/<id> — {"relationship", "how_to_verify"?} while
// pending. 404 when it isn't theirs; 400 NOT_EDITABLE once decided.
Json::Value PatchListingClaim(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp,
    int64_t claimId);

// DELETE /api/listing_claims/<id> — withdraw a pending claim or let go of an
// approved one. A rejected or revoked one stays (400 NOT_EDITABLE).
// {"deleted": true}
Json::Value DeleteListingClaim(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp,
    int64_t claimId);

}  // namespace Endpoints
