#include "admin_feedback.h"

#include <optional>
#include <string>
#include <string_view>

#include "business_logic/auth/session.h"
#include "business_logic/feedback/claim_helper.h"
#include "business_logic/feedback/feedback_notifications.h"
#include "business_logic/feedback/feedback_queue_helper.h"
#include "business_logic/feedback/feedback_settings.h"
#include "db_schema/events.h"
#include "db_schema/guide_pages.h"
#include "db_schema/listing_claims.h"
#include "db_schema/listing_reports.h"
#include "db_schema/permissions.h"
#include "endpoints/endpoint_auth_helper.h"
#include "endpoints/feedback_json.h"
#include "sql_util/table_helpers/listing_claims.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "util/error_codes.h"
#include "util/error_response.h"

namespace Endpoints {
namespace {

using FeedbackJson::BodyReader;
using FeedbackJson::Handle;

constexpr int64_t kDefaultLimit = 50;
constexpr int64_t kMaxLimit = 200;

bool Holds(Auth::Session& session, Transaction& transaction, std::string_view permission) {
    try {
        return session.ActiveUserHasPermission(transaction, permission);
    }
    catch (const std::exception&) {
        // Thrown when the permission isn't seeded. Fail closed, as
        // get_event_detail does.
        return false;
    }
}

// Runs `body` in a transaction for someone who works the queue, with the
// domains their permissions reach; 401 signed out, 403 with neither.
template <class Body>
Json::Value AsWorker(EndpointAuthHelper& endpointAuthHelper, crow::response& resp, Body body) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }
    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        Auth::Session& session = endpointAuthHelper.GetSession();
        if (!session.IsLoggedIn()) {
            resp = ErrorResponse::NotAuthenticated("Login required");
            return;
        }
        Feedback::FeedbackWorker worker;
        worker.personId = session.GetPersonId();
        worker.domains.events = Holds(session, transaction, DbSchema::kPermissionManageEvents);
        worker.domains.guide = Holds(session, transaction, DbSchema::kPermissionManageGuide);
        if (!worker.domains.Any()) {
            resp = ErrorResponse::NotAuthorized("Missing required permission");
            return;
        }
        result = body(transaction, worker);
    });
    return result;
}

crow::response BadQuery(std::string_view field, std::string_view detail) {
    return ErrorResponse::Create(
        ErrorCodes::kValidationError, ErrorCodes::GetTitleForType(ErrorCodes::kValidationError),
        ErrorCodes::GetStatusForType(ErrorCodes::kValidationError), detail,
        { { "error_code", Json::Value(std::string(Feedback::kFeedbackErrorBadValue)) },
          { "field", Json::Value(std::string(field)) } });
}

// A query value that must be one of `allowed` ("" always is).
bool OneOf(std::string_view value, std::initializer_list<std::string_view> allowed) {
    if (value.empty()) return true;
    for (std::string_view each : allowed) {
        if (value == each) return true;
    }
    return false;
}

std::string Query(const crow::request& req, const char* name) {
    const char* value = req.url_params.get(name);
    return value == nullptr ? std::string() : std::string(value);
}

// A whole number from the query, or nullopt when it isn't one.
std::optional<int64_t> QueryInt(const crow::request& req, const char* name, int64_t fallback) {
    const std::string text = Query(req, name);
    if (text.empty()) return fallback;
    try {
        size_t used = 0;
        const int64_t value = std::stoll(text, &used);
        if (used != text.size()) return std::nullopt;
        return value;
    }
    catch (const std::exception&) {
        return std::nullopt;
    }
}

Json::Value Decision(int64_t id, std::string_view status, bool emailed) {
    return Json::Value(Json::JsonObject{
        { "id", Json::Value(id) },
        { "status", Json::Value(std::string(status)) },
        { "emailed", Json::Value(emailed) },
    });
}

Json::Value NumberJson(const Feedback::FeedbackNumberSetting& setting, int64_t value) {
    return Json::Value(Json::JsonObject{
        { "value", Json::Value(value) },
        { "default", Json::Value(setting.defaultValue) },
        { "min", Json::Value(setting.min) },
        { "max", Json::Value(setting.max) },
    });
}

Json::Value SettingsJson(const Feedback::FeedbackSettings& settings) {
    return Json::Value(Json::JsonObject{
        { std::string(Feedback::kFeedbackKeepDaysRange.field),
          NumberJson(Feedback::kFeedbackKeepDaysRange, settings.keepDays) },
        { std::string(Secrets::kFeedbackAcceptSignedOut),
          Json::Value(Json::JsonObject{
              { "value", Json::Value(settings.acceptSignedOut) },
              { "default", Json::Value(Feedback::kFeedbackAcceptSignedOutDefault) },
          }) },
        { std::string(Feedback::kFeedbackMessageMaxLengthRange.field),
          NumberJson(Feedback::kFeedbackMessageMaxLengthRange, settings.messageMaxLength) },
        { std::string(Feedback::kFeedbackSignedOutVisitorHourlyRange.field),
          NumberJson(Feedback::kFeedbackSignedOutVisitorHourlyRange, settings.signedOutVisitorHourly) },
        { std::string(Feedback::kFeedbackSignedOutSiteHourlyRange.field),
          NumberJson(Feedback::kFeedbackSignedOutSiteHourlyRange, settings.signedOutSiteHourly) },
        { std::string(Feedback::kFeedbackMemberHourlyRange.field),
          NumberJson(Feedback::kFeedbackMemberHourlyRange, settings.memberHourly) },
    });
}

class SetupRouting : public RoutingBase {
public:
    void AddRoute(WebApp* webApp) override {
        CROW_ROUTE(webApp->GetApp(), "/api/admin/feedback/reports")
            .methods(crow::HTTPMethod::Get)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return GetAdminFeedbackReports(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/admin/feedback/reports")
            .methods(crow::HTTPMethod::Post)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return PostAdminFeedbackTip(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/admin/feedback/reports/<int>/resolve")
            .methods(crow::HTTPMethod::Post)(
                [=](const crow::request& req, crow::response& resp, int64_t reportId) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return PostAdminResolveFeedbackReport(helper, req, resp, reportId);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/admin/feedback/claims")
            .methods(crow::HTTPMethod::Get)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return GetAdminFeedbackClaims(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/admin/feedback/claims/<int>/review")
            .methods(crow::HTTPMethod::Post)(
                [=](const crow::request& req, crow::response& resp, int64_t claimId) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return PostAdminReviewFeedbackClaim(helper, req, resp, claimId);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/admin/feedback/summary")
            .methods(crow::HTTPMethod::Get)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return GetAdminFeedbackSummary(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/admin/feedback/email_pace")
            .methods(crow::HTTPMethod::Get)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return GetAdminFeedbackEmailPace(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/admin/feedback/email_pace")
            .methods(crow::HTTPMethod::Put)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return PutAdminFeedbackEmailPace(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/admin/feedback/settings")
            .methods(crow::HTTPMethod::Get)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return GetAdminFeedbackSettings(helper, req, resp);
                    });
                });
        CROW_ROUTE(webApp->GetApp(), "/api/admin/feedback/settings")
            .methods(crow::HTTPMethod::Patch)(
                [=](const crow::request& req, crow::response& resp) {
                    Handle(webApp, req, resp, [&](EndpointAuthHelper& helper) {
                        return PatchAdminFeedbackSettings(helper, req, resp);
                    });
                });
    }
} g_setupRouting;

}  // namespace

Json::Value GetAdminFeedbackReports(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp) {
    return AsWorker(endpointAuthHelper, resp,
        [&](Transaction& transaction, const Feedback::FeedbackWorker& worker) -> Json::Value {
            const std::string status = Query(req, "status");
            if (!OneOf(status, { DbSchema::kListingReportsStatusNew, DbSchema::kListingReportsStatusResolved,
                                 DbSchema::kListingReportsStatusDismissed })) {
                resp = BadQuery("status", "status must be new, resolved or dismissed");
                return {};
            }
            const std::string membersOnly = Query(req, "members_only");
            if (!OneOf(membersOnly, { "true", "false" })) {
                resp = BadQuery("members_only", "members_only must be true or false");
                return {};
            }
            const std::optional<int64_t> limit = QueryInt(req, "limit", kDefaultLimit);
            if (!limit || *limit < 1 || *limit > kMaxLimit) {
                resp = BadQuery("limit", "limit must be a whole number from 1 to 200");
                return {};
            }
            const std::optional<int64_t> offset = QueryInt(req, "offset", 0);
            if (!offset || *offset < 0) {
                resp = BadQuery("offset", "offset must be a whole number, 0 or more");
                return {};
            }
            Json::JsonArray items;
            for (const KeyValueTable& row :
                 Feedback::FeedbackQueueHelper(endpointAuthHelper.GetDatabaseHelper())
                     .ListReports(transaction, worker, status, membersOnly == "true", *limit, *offset)) {
                items.push_back(FeedbackJson::ReportJson(row, true));
            }
            resp.code = 200;
            return Json::Value(Json::JsonObject{ { "items", Json::Value(items) } });
        });
}

Json::Value PostAdminResolveFeedbackReport(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp,
    int64_t reportId) {
    return AsWorker(endpointAuthHelper, resp,
        [&](Transaction& transaction, const Feedback::FeedbackWorker& worker) -> Json::Value {
            BodyReader reader(req.body);
            Feedback::ResolveRequest request;
            reader.String("outcome", request.outcome);
            reader.String("notes", request.notes);
            reader.Bool("stamp_verified", request.stampVerified);
            reader.Bool("notify", request.notify);
            if (!reader.Ok()) {
                resp = reader.Refusal();
                return {};
            }
            const Feedback::FeedbackResult resolved =
                Feedback::FeedbackQueueHelper(endpointAuthHelper.GetDatabaseHelper())
                    .Resolve(transaction, *endpointAuthHelper.GetSecretsHelper(),
                             endpointAuthHelper.GetMailHelper(), reportId, request, worker,
                             FeedbackJson::DbNowUs(transaction));
            if (!resolved.ok) {
                resp = FeedbackJson::Refusal(resolved);
                return {};
            }
            resp.code = 200;
            return Decision(reportId, request.outcome, resolved.emailed);
        });
}

Json::Value PostAdminFeedbackTip(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp) {
    return AsWorker(endpointAuthHelper, resp,
        [&](Transaction& transaction, const Feedback::FeedbackWorker& worker) -> Json::Value {
            BodyReader reader(req.body);
            Feedback::HandTipRequest request;
            reader.String("source", request.source);
            reader.String("message", request.message);
            reader.String("reply_email", request.replyEmail);
            if (!reader.Ok()) {
                resp = reader.Refusal();
                return {};
            }
            const Feedback::FeedbackResult added =
                Feedback::FeedbackQueueHelper(endpointAuthHelper.GetDatabaseHelper())
                    .AddHandTip(transaction, worker, request);
            if (!added.ok) {
                resp = FeedbackJson::Refusal(added);
                return {};
            }
            // A tip has no target, so the target fields read empty.
            KeyValueTable row = TableHelpers::ListingReports(endpointAuthHelper.GetDatabaseHelper())
                                    .GetById(transaction, added.id);
            row[std::string(Feedback::kReportCanNotifyField)] =
                Feedback::FeedbackQueueHelper(endpointAuthHelper.GetDatabaseHelper()).CanNotify(transaction, row)
                    ? "t" : "f";
            resp.code = 200;
            return FeedbackJson::ReportJson(row, true);
        });
}

Json::Value GetAdminFeedbackClaims(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp) {
    return AsWorker(endpointAuthHelper, resp,
        [&](Transaction& transaction, const Feedback::FeedbackWorker& worker) -> Json::Value {
            const std::string status = Query(req, "status");
            if (!OneOf(status, { DbSchema::kListingClaimsStatusPending, DbSchema::kListingClaimsStatusApproved,
                                 DbSchema::kListingClaimsStatusRejected, DbSchema::kListingClaimsStatusRevoked })) {
                resp = BadQuery("status", "status must be pending, approved, rejected or revoked");
                return {};
            }
            Json::JsonArray items;
            for (const KeyValueTable& row :
                 Feedback::FeedbackQueueHelper(endpointAuthHelper.GetDatabaseHelper())
                     .ListClaims(transaction, worker, status)) {
                items.push_back(FeedbackJson::ClaimJson(row, true));
            }
            resp.code = 200;
            return Json::Value(Json::JsonObject{ { "items", Json::Value(items) } });
        });
}

Json::Value PostAdminReviewFeedbackClaim(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp,
    int64_t claimId) {
    return AsWorker(endpointAuthHelper, resp,
        [&](Transaction& transaction, const Feedback::FeedbackWorker& worker) -> Json::Value {
            BodyReader reader(req.body);
            std::string decision;
            std::string notes;
            reader.String("decision", decision);
            reader.String("notes", notes);
            if (!reader.Ok()) {
                resp = reader.Refusal();
                return {};
            }
            const Feedback::FeedbackResult reviewed =
                Feedback::ClaimHelper(endpointAuthHelper.GetDatabaseHelper())
                    .Review(transaction, *endpointAuthHelper.GetSecretsHelper(),
                            endpointAuthHelper.GetMailHelper(), claimId, decision, notes, worker);
            if (!reviewed.ok) {
                resp = FeedbackJson::Refusal(reviewed);
                return {};
            }
            const std::string status = TableHelpers::ListingClaims(endpointAuthHelper.GetDatabaseHelper())
                                           .GetById(transaction, claimId)
                                           .at(std::string(DbSchema::kListingClaimsStatus));
            resp.code = 200;
            return Decision(claimId, status, reviewed.emailed);
        });
}

Json::Value GetAdminFeedbackSummary(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& /*req*/, crow::response& resp) {
    return AsWorker(endpointAuthHelper, resp,
        [&](Transaction& transaction, const Feedback::FeedbackWorker& worker) -> Json::Value {
            const Feedback::FeedbackSummary summary =
                Feedback::FeedbackQueueHelper(endpointAuthHelper.GetDatabaseHelper()).Summary(transaction, worker);
            resp.code = 200;
            return Json::Value(Json::JsonObject{
                { "new_reports", Json::Value(summary.newReports) },
                { "pending_claims", Json::Value(summary.pendingClaims) },
            });
        });
}

Json::Value GetAdminFeedbackEmailPace(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& /*req*/, crow::response& resp) {
    return AsWorker(endpointAuthHelper, resp,
        [&](Transaction& transaction, const Feedback::FeedbackWorker& worker) -> Json::Value {
            resp.code = 200;
            return Json::Value(Json::JsonObject{
                { "pace", Json::Value(Feedback::FeedbackNotifications(endpointAuthHelper.GetDatabaseHelper())
                                          .GetEmailPace(transaction, worker.personId)) },
            });
        });
}

Json::Value PutAdminFeedbackEmailPace(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp) {
    return AsWorker(endpointAuthHelper, resp,
        [&](Transaction& transaction, const Feedback::FeedbackWorker& worker) -> Json::Value {
            BodyReader reader(req.body);
            std::string pace;
            reader.String("pace", pace);
            if (!reader.Ok()) {
                resp = reader.Refusal();
                return {};
            }
            Feedback::FeedbackNotifications notifications(endpointAuthHelper.GetDatabaseHelper());
            const Feedback::FeedbackResult saved = notifications.SetEmailPace(
                transaction, worker.personId, pace, FeedbackJson::DbNowUs(transaction));
            if (!saved.ok) {
                resp = FeedbackJson::Refusal(saved);
                return {};
            }
            resp.code = 200;
            return Json::Value(Json::JsonObject{
                { "pace", Json::Value(notifications.GetEmailPace(transaction, worker.personId)) },
            });
        });
}

Json::Value GetAdminFeedbackSettings(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& /*req*/, crow::response& resp) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }
    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        if (!endpointAuthHelper.RequirePermission(transaction, DbSchema::kPermissionAdminPortal, resp)) {
            return;
        }
        result = SettingsJson(Feedback::LoadFeedbackSettings(*endpointAuthHelper.GetSecretsHelper(), transaction));
        resp.code = 200;
    });
    return result;
}

Json::Value PatchAdminFeedbackSettings(
    EndpointAuthHelper& endpointAuthHelper, const crow::request& req, crow::response& resp) {
    auto tp = endpointAuthHelper.GetTransactionProvider();
    if (!tp) {
        resp = ErrorResponse::InternalError("Database unavailable");
        return {};
    }
    Json::Value result;
    tp->RunInTransaction([&](Transaction& transaction) {
        if (!endpointAuthHelper.RequirePermission(transaction, DbSchema::kPermissionAdminPortal, resp)) {
            return;
        }
        BodyReader reader(req.body);
        Feedback::FeedbackSettingsUpdate update;
        reader.OptionalInt(Feedback::kFeedbackKeepDaysRange.field, update.keepDays);
        reader.OptionalBool(Secrets::kFeedbackAcceptSignedOut, update.acceptSignedOut);
        reader.OptionalInt(Feedback::kFeedbackMessageMaxLengthRange.field, update.messageMaxLength);
        reader.OptionalInt(Feedback::kFeedbackSignedOutVisitorHourlyRange.field, update.signedOutVisitorHourly);
        reader.OptionalInt(Feedback::kFeedbackSignedOutSiteHourlyRange.field, update.signedOutSiteHourly);
        reader.OptionalInt(Feedback::kFeedbackMemberHourlyRange.field, update.memberHourly);
        if (!reader.Ok()) {
            resp = reader.Refusal();
            return;
        }
        const Feedback::SaveFeedbackSettingsResult saved =
            Feedback::SaveFeedbackSettings(*endpointAuthHelper.GetSecretsHelper(), transaction, update);
        if (!saved.ok) {
            resp = ErrorResponse::Create(
                ErrorCodes::kValidationError, ErrorCodes::GetTitleForType(ErrorCodes::kValidationError),
                ErrorCodes::GetStatusForType(ErrorCodes::kValidationError),
                saved.field + " is outside its allowed range",
                { { "error_code", Json::Value(saved.errorCode) }, { "field", Json::Value(saved.field) } });
            return;
        }
        result = SettingsJson(saved.settings);
        resp.code = 200;
    });
    return result;
}

}  // namespace Endpoints
