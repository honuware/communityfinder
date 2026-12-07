#include "admin_feedback_jobs.h"

#include "business_logic/jobs/scheduled_jobs.h"
#include "endpoints/endpoint_auth_helper.h"
#include "endpoints/scheduled_job_handler.h"

namespace Endpoints {
namespace {

class SetupRouting : public RoutingBase {
public:
    void AddRoute(WebApp* webApp) override {
        CROW_ROUTE(webApp->GetApp(), "/api/admin/notify_feedback_queue")
            .methods(crow::HTTPMethod::Post)(
                [=](const crow::request& req, crow::response& resp) {
                    HandleScheduledJobPost(webApp, req, resp, &PostAdminNotifyFeedbackQueue);
                });
        CROW_ROUTE(webApp->GetApp(), "/api/admin/purge_old_feedback")
            .methods(crow::HTTPMethod::Post)(
                [=](const crow::request& req, crow::response& resp) {
                    HandleScheduledJobPost(webApp, req, resp, &PostAdminPurgeOldFeedback);
                });
    }
} g_setupRouting;

}  // namespace

Json::Value PostAdminNotifyFeedbackQueue(
    EndpointAuthHelper& endpointAuthHelper, const crow::request&, crow::response& resp) {
    return PostScheduledJob(endpointAuthHelper, resp, Jobs::kJobNotifyFeedbackQueue, &Jobs::RunScheduledJob);
}

Json::Value PostAdminPurgeOldFeedback(
    EndpointAuthHelper& endpointAuthHelper, const crow::request&, crow::response& resp) {
    return PostScheduledJob(endpointAuthHelper, resp, Jobs::kJobPurgeOldFeedback, &Jobs::RunScheduledJob);
}

}  // namespace Endpoints
