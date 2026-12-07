#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <crow.h>

#include "business_logic/feedback/feedback_result.h"
#include "endpoints/endpoint_auth_helper.h"
#include "sql_util/database_common.h"
#include "util/error_response.h"
#include "util/json_value.h"

class Transaction;

// CM1 §4 — what the feedback routes share: reading a body, answering a
// helper's refusal, and the rows as JSON.
namespace Endpoints::FeedbackJson {

// Reads a JSON object's fields by type only; whether a value is acceptable is
// the helper's call. Absent and null both mean "not given". After the first
// problem the rest are skipped, and Problem()/Field() say what and where.
class BodyReader {
public:
    // "Request body must be JSON" / "…a JSON object" when it isn't one.
    explicit BodyReader(const std::string& text);

    void String(std::string_view name, std::string& out);
    void Int(std::string_view name, int64_t& out);
    void OptionalInt(std::string_view name, std::optional<int64_t>& out);
    void Bool(std::string_view name, bool& out);
    void OptionalBool(std::string_view name, std::optional<bool>& out);
    // Whether the field is there and not null.
    bool Has(std::string_view name) const;

    bool Ok() const { return problem_.empty(); }
    const std::string& Problem() const { return problem_; }
    const std::string& Field() const { return field_; }
    // The 400 for the first problem.
    crow::response Refusal() const;

private:
    const Json::Value* Child(std::string_view name) const;
    void Fail(std::string_view name, std::string_view what);

    Json::Value body_;
    std::string problem_;
    std::string field_;
    bool notJson_ = false;
};

// A helper's refusal: 401 SIGN_IN_REQUIRED, 403 EMAIL_NOT_CONFIRMED and
// NOT_OWNER, 404 NOT_FOUND, 429 RATE_LIMITED, 400 for the rest. The body
// carries `error_code`, and `field` when there is one.
crow::response Refusal(const Feedback::FeedbackResult& result);

// A report or tip. The curators' view adds the review's notes and who
// decided; the sender's own view leaves them out.
Json::Value ReportJson(const KeyValueTable& row, bool forCurator);

// A claim. The claimant sees the curator's note; the curators' view adds the
// claimant's name and email and who decided.
Json::Value ClaimJson(const KeyValueTable& row, bool forCurator);

// now_us(), the clock the tables stamp with.
int64_t DbNowUs(Transaction& transaction);

// The request handled the way every route here is: an EndpointAuthHelper,
// the handler's JSON written on a 200, and a thrown error as a 500.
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

}  // namespace Endpoints::FeedbackJson
