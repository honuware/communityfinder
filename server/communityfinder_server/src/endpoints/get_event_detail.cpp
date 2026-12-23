#include "get_event_detail.h"

#include <optional>

#include "business_logic/events/event_helper.h"
#include "business_logic/events/event_preferences.h"
#include "endpoints/endpoint_auth_helper.h"
#include "endpoints/events_json.h"
#include "endpoints/events_reviewer.h"
#include "util/error_response.h"

namespace Endpoints {
namespace {

void HandleGet(WebApp* webApp, const crow::request& req, crow::response& resp, int64_t eventId) {
    try {
        EndpointAuthHelper endpointAuthHelper(*webApp, req, resp);
        endpointAuthHelper.Initialize();
        Json::Value result = GetEventDetail(endpointAuthHelper, req, resp, eventId);
        if (resp.code == 200) {
            resp.set_header("Content-Type", "application/json");
            resp.write(result.ToString());
        }
        // A 404 too: the same address can answer a curator, or a later visit.
        resp.set_header("Cache-Control", kEventsCacheControl);
    }
    catch (std::exception& e) {
        resp = ErrorResponse::InternalError(e.what());
    }
    resp.end();
}

class SetupRouting : public RoutingBase {
public:
    void AddRoute(WebApp* webApp) override {
        CROW_ROUTE(webApp->GetApp(), "/api/events/<int>")
            .methods(crow::HTTPMethod::Get)(
                [=](const crow::request& req, crow::response& resp, int64_t eventId) {
                    HandleGet(webApp, req, resp, eventId);
                });
    }
} g_setupRouting;

}  // namespace

Json::Value GetEventDetail(
    EndpointAuthHelper& endpointAuthHelper,
    const crow::request& /*req*/,
    crow::response& resp,
    int64_t eventId) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }

    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        Events::EventHelper helper = Events::MakePublicEventHelper(
            endpointAuthHelper.GetDatabaseHelper(), *endpointAuthHelper.GetSecretsHelper(),
            transaction);
        const Events::AdultVisibility visibility = Events::ResolveAdultVisibility(
            endpointAuthHelper.GetDatabaseHelper(), transaction, endpointAuthHelper.GetSession(),
            Events::EventPlace::kOwnPage, helper.VisibilitySettings(transaction));
        std::optional<Events::EventDetail> detail =
            helper.GetEventDetail(transaction, eventId, visibility);
        const bool reviewer = HoldsManageEvents(endpointAuthHelper, transaction);
        // Archived events stay readable (EV4 OQ3), so an old link still works,
        // until the past-events window passes them (§10). A curator still sees
        // every event, 18+ ones with the switch off included (EV7).
        if (!detail || (!detail->isPublic && !reviewer)) {
            resp = ErrorResponse::NotFound("Event not found");
            return;
        }
        result = PublicEventToJson(detail->event);
        // CM3: only here, not on the lists, and only once the event is visible
        // (or to a curator's preview).
        result["gallery"] = GalleryToJson(detail->gallery);
        // EV7: whether the page asks the 18+ question first.
        result["gated"] = Json::Value(detail->gated);
        if (reviewer) {
            // The status alone doesn't say: an approved 18+ event isn't public
            // while the switch is off.
            result["is_public"] = Json::Value(detail->isPublic);
            result["status"] = detail->status;
            result["review_notes"] = detail->reviewNotes;
        }
        resp.code = 200;
    });

    return result;
}

}  // namespace Endpoints
