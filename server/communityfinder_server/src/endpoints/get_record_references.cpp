#include "get_record_references.h"

#include <stdexcept>
#include <vector>

#include "business_logic/record_references.h"
#include "endpoints/endpoint_auth_helper.h"
#include "util/error_response.h"

namespace Endpoints {
namespace {

void Handle(WebApp* webApp, const crow::request& req, crow::response& resp,
            const std::string& table, int64_t id) {
    try {
        EndpointAuthHelper endpointAuthHelper(*webApp, req, resp);
        endpointAuthHelper.Initialize();
        const Json::Value result = GetRecordReferences(endpointAuthHelper, req, resp, table, id);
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
        CROW_ROUTE(webApp->GetApp(), "/api/curation/record_references/<string>/<int>")
            .methods(crow::HTTPMethod::Get)(
                [=](const crow::request& req, crow::response& resp, const std::string& table,
                    int64_t id) {
                    Handle(webApp, req, resp, URLDecode(table), id);
                });
    }
} g_setupRouting;

}  // namespace

Json::Value GetRecordReferences(
    EndpointAuthHelper& endpointAuthHelper,
    const crow::request& /*req*/,
    crow::response& resp,
    const std::string& table,
    int64_t id) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }

    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        // Gated as a delete of the record would be: whoever may delete it may
        // know what the delete would take with it.
        if (!endpointAuthHelper.RequireTableWriteAccess(transaction, table, resp)) {
            return;
        }
        std::vector<Curation::ReferenceCount> counts;
        try {
            counts = Curation::CountReferences(
                transaction, endpointAuthHelper.GetDatabaseInfo(), table, id);
        }
        catch (const std::invalid_argument& e) {
            resp = ErrorResponse::BadRequest(e.what());
            return;
        }
        Json::JsonArray references;
        for (const Curation::ReferenceCount& count : counts) {
            references.push_back(Json::Value(Json::JsonObject{
                { "table", count.table },
                { "column", count.column },
                { "count", count.count },
            }));
        }
        result = Json::Value(Json::JsonObject{ { "references", Json::Value(references) } });
        resp.code = 200;
    });

    return result;
}

}  // namespace Endpoints
