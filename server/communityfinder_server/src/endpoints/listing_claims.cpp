#include "listing_claims.h"

#include <string>

#include "business_logic/auth/session.h"
#include "business_logic/feedback/claim_helper.h"
#include "endpoints/endpoint_auth_helper.h"
#include "endpoints/feedback_json.h"
#include "util/error_response.h"

namespace Endpoints {
namespace {

using FeedbackJson::BodyReader;
using FeedbackJson::Handle;

// The member's claim with this id, as "Listings you manage" shows it.
Json::Value OwnClaim(Transaction& transaction, Feedback::ClaimHelper& helper,
                     Secrets::SecretsHelper& secrets, int64_t personId, int64_t claimId) {
    for (const KeyValueTable& row : helper.ListOwn(transaction, secrets, personId)) {
        if (row.at("id") == std::to_string(claimId)) {
            return FeedbackJson::ClaimJson(row, false);
        }
    }
    return {};
}

// Runs `body` in a transaction for a signed-in member; 401 otherwise.
template <class Body>
Json::Value AsMember(EndpointAuthHelper& endpointAuthHelper, crow::response& resp,
                     std::string_view signedOutDetail, Body body) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }
    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        Auth::Session& session = endpointAuthHelper.GetSession();
        if (!session.IsLoggedIn()) {
            resp = ErrorResponse::NotAuthenticated(signedOutDetail);
            return;
        }
        Feedback::ClaimHelper helper(endpointAuthHelper.GetDatabaseHelper());
        result = body(transaction, helper, session.GetPersonId());
    });
    return result;
}

class SetupRouting : public RoutingBase {
public:
    void AddRoute(WebApp* webApp) override {
        CROW_ROUTE(webApp->GetApp(), "/api/listing_claims")
            .methods(crow::HTTPMethod::Post)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return PostListingClaim(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/listing_claims/mine")
            .methods(crow::HTTPMethod::Get)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return GetMyListingClaims(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/listing_claims/<int>")
            .methods(crow::HTTPMethod::Patch)(
                [=](const crow::request& req, crow::response& resp, int64_t claimId) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return PatchListingClaim(helper, req, resp, claimId);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/listing_claims/<int>")
            .methods(crow::HTTPMethod::Delete)(
                [=](const crow::request& req, crow::response& resp, int64_t claimId) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return DeleteListingClaim(helper, req, resp, claimId);
                    });
                });
    }
} g_setupRouting;

}  // namespace

Json::Value PostListingClaim(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp) {
    return AsMember(endpointAuthHelper, resp, "Sign in to claim a listing",
        [&](Transaction& transaction, Feedback::ClaimHelper& helper, int64_t personId) -> Json::Value {
            BodyReader reader(req.body);
            Feedback::ClaimRequest request;
            reader.String("target_type", request.targetType);
            reader.Int("target_id", request.targetId);
            reader.String("relationship", request.relationship);
            reader.String("how_to_verify", request.howToVerify);
            if (!reader.Ok()) {
                resp = reader.Refusal();
                return {};
            }
            const Feedback::FeedbackResult claimed = helper.Submit(transaction, personId, request);
            if (!claimed.ok) {
                resp = FeedbackJson::Refusal(claimed);
                return {};
            }
            resp.code = 200;
            return OwnClaim(transaction, helper, *endpointAuthHelper.GetSecretsHelper(), personId, claimed.id);
        });
}

Json::Value GetMyListingClaims(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& /*req*/, crow::response& resp) {
    return AsMember(endpointAuthHelper, resp, "Sign in to see the listings you manage",
        [&](Transaction& transaction, Feedback::ClaimHelper& helper, int64_t personId) -> Json::Value {
            Json::JsonArray items;
            for (const KeyValueTable& row :
                 helper.ListOwn(transaction, *endpointAuthHelper.GetSecretsHelper(), personId)) {
                items.push_back(FeedbackJson::ClaimJson(row, false));
            }
            resp.code = 200;
            return Json::Value(Json::JsonObject{ { "items", Json::Value(items) } });
        });
}

Json::Value PatchListingClaim(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp,
    int64_t claimId) {
    return AsMember(endpointAuthHelper, resp, "Sign in to change your claim",
        [&](Transaction& transaction, Feedback::ClaimHelper& helper, int64_t personId) -> Json::Value {
            BodyReader reader(req.body);
            std::string relationship;
            std::string howToVerify;
            reader.String("relationship", relationship);
            reader.String("how_to_verify", howToVerify);
            if (!reader.Ok()) {
                resp = reader.Refusal();
                return {};
            }
            const Feedback::FeedbackResult changed =
                helper.UpdateOwn(transaction, personId, claimId, relationship, howToVerify);
            if (!changed.ok) {
                resp = FeedbackJson::Refusal(changed);
                return {};
            }
            resp.code = 200;
            return OwnClaim(transaction, helper, *endpointAuthHelper.GetSecretsHelper(), personId, claimId);
        });
}

Json::Value DeleteListingClaim(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& /*req*/, crow::response& resp,
    int64_t claimId) {
    return AsMember(endpointAuthHelper, resp, "Sign in to change your claim",
        [&](Transaction& transaction, Feedback::ClaimHelper& helper, int64_t personId) -> Json::Value {
            const Feedback::FeedbackResult deleted = helper.DeleteOwn(transaction, personId, claimId);
            if (!deleted.ok) {
                resp = FeedbackJson::Refusal(deleted);
                return {};
            }
            resp.code = 200;
            return Json::Value(Json::JsonObject{ { "deleted", Json::Value(true) } });
        });
}

}  // namespace Endpoints
