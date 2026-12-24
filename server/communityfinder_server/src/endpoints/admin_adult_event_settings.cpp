#include "admin_adult_event_settings.h"

#include <string>

#include "business_logic/events/adult_event_settings.h"
#include "db_schema/permissions.h"
#include "endpoints/endpoint_auth_helper.h"
#include "util/error_response.h"

namespace Endpoints {
namespace {

Json::Value SettingsJson(const Events::AdultEventSettings& settings) {
    return Json::Value(Json::JsonObject{
        { std::string(Events::kAdultEventSettingListed), Json::Value(settings.listed) },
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
    resp.end();
}

class SetupRouting : public RoutingBase {
public:
    void AddRoute(WebApp* webApp) override {
        CROW_ROUTE(webApp->GetApp(), "/api/admin/adult_event_settings")
            .methods(crow::HTTPMethod::Get)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return GetAdminAdultEventSettings(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/admin/adult_event_settings")
            .methods(crow::HTTPMethod::Put)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return PutAdminAdultEventSettings(helper, req, resp);
                    });
                });
    }
} g_setupRouting;

}  // namespace

Json::Value GetAdminAdultEventSettings(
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
        if (!endpointAuthHelper.RequirePermission(
                transaction, DbSchema::kPermissionAdminPortal, resp)) {
            return;
        }
        result = SettingsJson(Events::LoadAdultEventSettings(
            *endpointAuthHelper.GetSecretsHelper(), transaction));
        resp.code = 200;
    });

    return result;
}

Json::Value PutAdminAdultEventSettings(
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
        if (!endpointAuthHelper.RequirePermission(
                transaction, DbSchema::kPermissionAdminPortal, resp)) {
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

        const Json::Value* listed = nullptr;
        if (!body.HasChild(Events::kAdultEventSettingListed, &listed) || !listed->Is<bool>()) {
            resp = ErrorResponse::ValidationError(
                std::string(Events::kAdultEventSettingListed) + " must be true or false",
                Events::kAdultEventSettingListed);
            return;
        }
        result = SettingsJson(Events::SaveAdultEventSettings(
            *endpointAuthHelper.GetSecretsHelper(), transaction, { listed->Get<bool>() }));
        resp.code = 200;
    });

    return result;
}

}  // namespace Endpoints
