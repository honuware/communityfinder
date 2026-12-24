#include "event_preferences.h"

#include <optional>
#include <string>

#include "business_logic/events/event_preferences.h"
#include "endpoints/endpoint_auth_helper.h"
#include "util/error_codes.h"
#include "util/error_response.h"

namespace Endpoints {
namespace {

constexpr char kShowAdultEvents[] = "show_adult_events";

Json::Value PreferencesJson(const Events::EventPreferences& preferences) {
    return Json::Value(Json::JsonObject{
        { kShowAdultEvents, Json::Value(preferences.showAdultEvents) },
        { "available", Json::Value(preferences.available) },
    });
}

template <class Handler>
void Handle(WebApp* webApp, const crow::request& req, crow::response& resp, Handler handler) {
    try {
        EndpointAuthHelper endpointAuthHelper(*webApp, req, resp);
        endpointAuthHelper.Initialize();
        Json::Value result = handler(endpointAuthHelper);
        if (resp.code == 200) {
            resp.set_header("Content-Type", "application/json");
            resp.write(result.ToString());
        }
    }
    catch (std::exception& e) {
        resp = ErrorResponse::InternalError(e.what());
    }
    // One person's answer: no cache may keep it.
    resp.set_header("Cache-Control", "private, no-store");
    resp.end();
}

class SetupRouting : public RoutingBase {
public:
    void AddRoute(WebApp* webApp) override {
        CROW_ROUTE(webApp->GetApp(), "/api/event_preferences")
            .methods(crow::HTTPMethod::Get)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return GetEventPreferences(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/event_preferences")
            .methods(crow::HTTPMethod::Put)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return PutEventPreferences(helper, req, resp);
                    });
                });
    }
} g_setupRouting;

}  // namespace

Json::Value GetEventPreferences(
    EndpointAuthHelper& endpointAuthHelper,
    const crow::request& /*req*/,
    crow::response& resp) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }

    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        Auth::Session& session = endpointAuthHelper.GetSession();
        if (!session.IsLoggedIn()) {
            resp = ErrorResponse::NotAuthenticated("Sign in to see your event settings");
            return;
        }
        result = PreferencesJson(Events::LoadEventPreferences(
            endpointAuthHelper.GetDatabaseHelper(), *endpointAuthHelper.GetSecretsHelper(),
            transaction, session.GetPersonId()));
        resp.code = 200;
    });
    return result;
}

Json::Value PutEventPreferences(
    EndpointAuthHelper& endpointAuthHelper,
    const crow::request& req,
    crow::response& resp) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }

    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        Auth::Session& session = endpointAuthHelper.GetSession();
        if (!session.IsLoggedIn()) {
            resp = ErrorResponse::NotAuthenticated("Sign in to change your event settings");
            return;
        }

        Json::Value body;
        try {
            body = Json::Value::FromText(req.body);
        }
        catch (const std::exception&) {
            resp = ErrorResponse::BadRequest("Request body must be JSON");
            return;
        }
        const Json::Value* show = nullptr;
        if (!body.HasChild(kShowAdultEvents, &show) || !show->Is<bool>()) {
            resp = ErrorResponse::ValidationError(
                std::string(kShowAdultEvents) + " must be true or false", kShowAdultEvents);
            return;
        }

        const std::optional<Events::EventPreferences> saved = Events::SaveShowAdultEvents(
            endpointAuthHelper.GetDatabaseHelper(), *endpointAuthHelper.GetSecretsHelper(),
            transaction, session.GetPersonId(), show->Get<bool>());
        if (!saved) {
            resp = ErrorResponse::Create(
                ErrorCodes::kIdempotencyConflict, "Conflict", 409,
                "18+ events aren't listed here right now.");
            return;
        }
        result = PreferencesJson(*saved);
        resp.code = 200;
    });
    return result;
}

}  // namespace Endpoints
