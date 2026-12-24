#include "listing_reports.h"

#include <chrono>
#include <optional>
#include <string>

#include "business_logic/auth/proxy_trust.h"
#include "business_logic/auth/session.h"
#include "business_logic/feedback/feedback_settings.h"
#include "business_logic/feedback/report_helper.h"
#include "endpoints/endpoint_auth_helper.h"
#include "endpoints/feedback_json.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "util/error_response.h"

namespace Endpoints {
namespace {

using FeedbackJson::BodyReader;
using FeedbackJson::Handle;

int64_t SteadyNowUs() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

void ReadReport(BodyReader& reader, Feedback::ReportRequest& request) {
    reader.String("kind", request.kind);
    reader.String("target_type", request.targetType);
    reader.Int("target_id", request.targetId);
    reader.String("page_path", request.pagePath);
    reader.String("page_title", request.pageTitle);
    reader.String("message", request.message);
    reader.OptionalInt("effective_date_us", request.effectiveDateUs);
    reader.String("reply_email", request.replyEmail);
    reader.String("website", request.website);
}

// Both POSTs: read, check, submit. `personId` empty sends it signed out.
Json::Value Submit(EndpointAuthHelper& endpointAuthHelper, const crow::request& req,
                   crow::response& resp, bool asMember) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }
    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        Feedback::ReportSender sender;
        if (asMember) {
            Auth::Session& session = endpointAuthHelper.GetSession();
            if (!session.IsLoggedIn()) {
                resp = ErrorResponse::NotAuthenticated("Sign in to send this as yourself");
                return;
            }
            sender.personId = session.GetPersonId();
        }
        // No IP (no proxy header, no peer) is still one visitor, not a free pass.
        sender.visitor = Auth::ResolveClientIp(req);
        if (sender.visitor.empty()) {
            sender.visitor = "unknown";
        }

        BodyReader reader(req.body);
        Feedback::ReportRequest request;
        ReadReport(reader, request);
        if (!reader.Ok()) {
            resp = reader.Refusal();
            return;
        }

        Feedback::ReportHelper helper(endpointAuthHelper.GetDatabaseHelper());
        const Feedback::FeedbackResult sent = helper.Submit(
            transaction, *endpointAuthHelper.GetSecretsHelper(), request, sender,
            { Feedback::SharedSignedOutReportLimiter(), Feedback::SharedMemberReportLimiter() },
            SteadyNowUs());
        if (!sent.ok) {
            resp = FeedbackJson::Refusal(sent);
            return;
        }
        // The spam trap's answer is the same, so a bot learns nothing.
        // kept_with_account: it's under "Your contributions" (not for a
        // health listing), so the form knows whether to say so.
        result = Json::Value(Json::JsonObject{
            { "sent", Json::Value(true) },
            { "kept_with_account", Json::Value(sent.keptWithAccount) } });
        resp.code = 200;
    });
    return result;
}

class SetupRouting : public RoutingBase {
public:
    void AddRoute(WebApp* webApp) override {
        CROW_ROUTE(webApp->GetApp(), "/api/listing_reports")
            .methods(crow::HTTPMethod::Post)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return PostListingReport(helper, req, resp);
                    });
                });
        // Visitors who never signed in post this, and they have no csrft
        // cookie to echo. The route never reads the session and acts for no
        // one, so a forged post can do nothing a direct one couldn't. Members
        // post to /mine, which keeps the check.
        webApp->GetApp().get_middleware<CsrfGuard>().AllowWithoutToken("/api/listing_reports");

        CROW_ROUTE(webApp->GetApp(), "/api/listing_reports/policy")
            .methods(crow::HTTPMethod::Get)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return GetListingReportPolicy(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/listing_reports/mine")
            .methods(crow::HTTPMethod::Get)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return GetMyListingReports(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/listing_reports/mine")
            .methods(crow::HTTPMethod::Post)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return PostMyListingReport(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/listing_reports/<int>")
            .methods(crow::HTTPMethod::Patch)(
                [=](const crow::request& req, crow::response& resp, int64_t reportId) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return PatchListingReport(helper, req, resp, reportId);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/listing_reports/<int>")
            .methods(crow::HTTPMethod::Delete)(
                [=](const crow::request& req, crow::response& resp, int64_t reportId) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return DeleteListingReport(helper, req, resp, reportId);
                    });
                });
    }
} g_setupRouting;

}  // namespace

Json::Value PostListingReport(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp) {
    return Submit(endpointAuthHelper, req, resp, false);
}

Json::Value PostMyListingReport(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp) {
    return Submit(endpointAuthHelper, req, resp, true);
}

Json::Value GetListingReportPolicy(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& /*req*/, crow::response& resp) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }
    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        const Feedback::FeedbackSettings settings =
            Feedback::LoadFeedbackSettings(*endpointAuthHelper.GetSecretsHelper(), transaction);
        result = Json::Value(Json::JsonObject{
            { "accepts_signed_out", Json::Value(settings.acceptSignedOut) },
            { "message_max_length", Json::Value(settings.messageMaxLength) },
        });
        resp.code = 200;
    });
    return result;
}

Json::Value GetMyListingReports(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& /*req*/, crow::response& resp) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }
    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        Auth::Session& session = endpointAuthHelper.GetSession();
        if (!session.IsLoggedIn()) {
            resp = ErrorResponse::NotAuthenticated("Sign in to see your contributions");
            return;
        }
        Json::JsonArray items;
        for (const KeyValueTable& row : Feedback::ReportHelper(endpointAuthHelper.GetDatabaseHelper())
                                            .ListOwn(transaction, *endpointAuthHelper.GetSecretsHelper(),
                                                     session.GetPersonId())) {
            items.push_back(FeedbackJson::ReportJson(row, false));
        }
        result = Json::Value(Json::JsonObject{ { "items", Json::Value(items) } });
        resp.code = 200;
    });
    return result;
}

Json::Value PatchListingReport(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp,
    int64_t reportId) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }
    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        Auth::Session& session = endpointAuthHelper.GetSession();
        if (!session.IsLoggedIn()) {
            resp = ErrorResponse::NotAuthenticated("Sign in to change your report");
            return;
        }
        BodyReader reader(req.body);
        Feedback::ReportEditRequest edit;
        reader.String("kind", edit.kind);
        reader.String("message", edit.message);
        reader.OptionalInt("effective_date_us", edit.effectiveDateUs);
        reader.String("reply_email", edit.replyEmail);
        if (!reader.Ok()) {
            resp = reader.Refusal();
            return;
        }
        Feedback::ReportHelper helper(endpointAuthHelper.GetDatabaseHelper());
        const Feedback::FeedbackResult changed = helper.UpdateOwn(
            transaction, *endpointAuthHelper.GetSecretsHelper(), session.GetPersonId(), reportId, edit);
        if (!changed.ok) {
            resp = FeedbackJson::Refusal(changed);
            return;
        }
        for (const KeyValueTable& row : helper.ListOwn(transaction, *endpointAuthHelper.GetSecretsHelper(),
                                                     session.GetPersonId())) {
            if (row.at("id") == std::to_string(reportId)) {
                result = FeedbackJson::ReportJson(row, false);
            }
        }
        resp.code = 200;
    });
    return result;
}

Json::Value DeleteListingReport(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& /*req*/, crow::response& resp,
    int64_t reportId) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }
    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        Auth::Session& session = endpointAuthHelper.GetSession();
        if (!session.IsLoggedIn()) {
            resp = ErrorResponse::NotAuthenticated("Sign in to withdraw your report");
            return;
        }
        const Feedback::FeedbackResult deleted = Feedback::ReportHelper(endpointAuthHelper.GetDatabaseHelper())
            .DeleteOwn(transaction, session.GetPersonId(), reportId);
        if (!deleted.ok) {
            resp = FeedbackJson::Refusal(deleted);
            return;
        }
        result = Json::Value(Json::JsonObject{ { "deleted", Json::Value(true) } });
        resp.code = 200;
    });
    return result;
}

}  // namespace Endpoints
