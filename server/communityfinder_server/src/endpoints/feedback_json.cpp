#include "endpoints/feedback_json.h"

#include "business_logic/feedback/feedback_queue_helper.h"
#include "db_schema/listing_claims.h"
#include "db_schema/listing_reports.h"
#include "sql_util/database_access/transaction.h"
#include "util/error_codes.h"

namespace Endpoints::FeedbackJson {

namespace {

std::string Column(const KeyValueTable& row, std::string_view column) {
    auto it = row.find(std::string(column));
    return it == row.end() ? std::string() : it->second;
}

Json::Value Text(const KeyValueTable& row, std::string_view column) {
    return Json::Value(Column(row, column));
}

// NULL reads back as "".
Json::Value IntOrNull(const KeyValueTable& row, std::string_view column) {
    const std::string value = Column(row, column);
    return value.empty() ? Json::Value(nullptr) : Json::Value(static_cast<int64_t>(std::stoll(value)));
}

Json::Value Flag(const KeyValueTable& row, std::string_view column) {
    return Json::Value(Column(row, column) == "t");
}

// The target fields WithTargetFields added.
void AddTarget(Json::JsonObject& object, const KeyValueTable& row) {
    object["target_type"] = Text(row, "target_type");
    object["target_id"] = IntOrNull(row, "target_id");
    object["target_name"] = Text(row, "target_name");
    object["target_path"] = Text(row, "target_path");
    // Only in a member's own lists, for a listing that's still there but isn't
    // named to them (WithTargetFieldsFor).
    if (row.contains("target_withheld")) {
        object["target_withheld"] = Flag(row, "target_withheld");
    }
}

}  // namespace

BodyReader::BodyReader(const std::string& text) {
    try {
        body_ = Json::Value::FromText(text);
    }
    catch (const std::exception&) {
        notJson_ = true;
        problem_ = "Request body must be JSON";
        return;
    }
    if (!body_.HasChildren()) {
        problem_ = "The request body must be a JSON object";
    }
}

const Json::Value* BodyReader::Child(std::string_view name) const {
    const Json::Value* child = nullptr;
    if (!problem_.empty() || !body_.HasChild(name, &child) || child->IsNull()) {
        return nullptr;
    }
    return child;
}

bool BodyReader::Has(std::string_view name) const {
    return Child(name) != nullptr;
}

void BodyReader::Fail(std::string_view name, std::string_view what) {
    field_ = std::string(name);
    problem_ = std::string(name) + " must be " + std::string(what);
}

void BodyReader::String(std::string_view name, std::string& out) {
    if (const Json::Value* child = Child(name)) {
        if (const std::string* text = child->TryGet<std::string>()) {
            out = *text;
        } else {
            Fail(name, "a string");
        }
    }
}

void BodyReader::Int(std::string_view name, int64_t& out) {
    std::optional<int64_t> value;
    OptionalInt(name, value);
    if (value) out = *value;
}

void BodyReader::OptionalInt(std::string_view name, std::optional<int64_t>& out) {
    if (const Json::Value* child = Child(name)) {
        if (const int64_t* number = child->TryGet<int64_t>()) {
            out = *number;
        } else {
            Fail(name, "a whole number");
        }
    }
}

void BodyReader::Bool(std::string_view name, bool& out) {
    std::optional<bool> value;
    OptionalBool(name, value);
    if (value) out = *value;
}

void BodyReader::OptionalBool(std::string_view name, std::optional<bool>& out) {
    if (const Json::Value* child = Child(name)) {
        if (const bool* flag = child->TryGet<bool>()) {
            out = *flag;
        } else {
            Fail(name, "true or false");
        }
    }
}

crow::response BodyReader::Refusal() const {
    if (field_.empty()) {
        return ErrorResponse::BadRequest(problem_);
    }
    return ErrorResponse::ValidationError(problem_, field_);
}

crow::response Refusal(const Feedback::FeedbackResult& result) {
    std::string_view type = ErrorCodes::kValidationError;
    if (result.errorCode == Feedback::kFeedbackErrorSignInRequired) {
        type = ErrorCodes::kNotAuthenticated;
    } else if (result.errorCode == Feedback::kFeedbackErrorEmailNotConfirmed ||
               result.errorCode == Feedback::kFeedbackErrorNotOwner) {
        type = ErrorCodes::kNotAuthorized;
    } else if (result.errorCode == Feedback::kFeedbackErrorNotFound) {
        type = ErrorCodes::kNotFound;
    } else if (result.errorCode == Feedback::kFeedbackErrorRateLimited) {
        type = ErrorCodes::kTooManyAttempts;
    }
    Json::JsonObject extensions{ { "error_code", Json::Value(result.errorCode) } };
    if (!result.errorField.empty()) {
        extensions["field"] = Json::Value(result.errorField);
    }
    return ErrorResponse::Create(type, ErrorCodes::GetTitleForType(type),
                                 ErrorCodes::GetStatusForType(type), result.errorMessage, extensions);
}

Json::Value ReportJson(const KeyValueTable& row, bool forCurator) {
    Json::JsonObject object{
        { "id", IntOrNull(row, DbSchema::kListingReportsId) },
        { "kind", Text(row, DbSchema::kListingReportsKind) },
        { "page_path", Text(row, DbSchema::kListingReportsPagePath) },
        { "page_title", Text(row, DbSchema::kListingReportsPageTitle) },
        { "message", Text(row, DbSchema::kListingReportsMessage) },
        { "photo", Text(row, DbSchema::kListingReportsPhoto) },
        { "effective_date_us", IntOrNull(row, DbSchema::kListingReportsEffectiveDateUs) },
        { "reply_email", Text(row, DbSchema::kListingReportsReplyEmail) },
        { "from_member", Flag(row, DbSchema::kListingReportsFromMember) },
        { "from_owner", Flag(row, DbSchema::kListingReportsFromOwner) },
        { "source", Text(row, DbSchema::kListingReportsSource) },
        { "status", Text(row, DbSchema::kListingReportsStatus) },
        { "reviewed_us", IntOrNull(row, DbSchema::kListingReportsReviewedUs) },
        { "verified_stamped", Flag(row, DbSchema::kListingReportsVerifiedStamped) },
        { "created_us", IntOrNull(row, DbSchema::kListingReportsCreatedUs) },
        { "updated_us", IntOrNull(row, DbSchema::kListingReportsUpdatedUs) },
    };
    AddTarget(object, row);
    if (forCurator) {
        object["review_notes"] = Text(row, DbSchema::kListingReportsReviewNotes);
        object["reviewed_by_person_id"] = IntOrNull(row, DbSchema::kListingReportsReviewedByPersonId);
        // Whether "let them know" has someone to tell (the queue's rows carry it).
        object[std::string(Feedback::kReportCanNotifyField)] = Flag(row, Feedback::kReportCanNotifyField);
    }
    return Json::Value(object);
}

Json::Value ClaimJson(const KeyValueTable& row, bool forCurator) {
    Json::JsonObject object{
        { "id", IntOrNull(row, DbSchema::kListingClaimsId) },
        { "relationship", Text(row, DbSchema::kListingClaimsRelationship) },
        { "how_to_verify", Text(row, DbSchema::kListingClaimsHowToVerify) },
        { "status", Text(row, DbSchema::kListingClaimsStatus) },
        { "review_notes", Text(row, DbSchema::kListingClaimsReviewNotes) },
        { "reviewed_us", IntOrNull(row, DbSchema::kListingClaimsReviewedUs) },
        { "created_us", IntOrNull(row, DbSchema::kListingClaimsCreatedUs) },
        { "updated_us", IntOrNull(row, DbSchema::kListingClaimsUpdatedUs) },
    };
    AddTarget(object, row);
    if (forCurator) {
        object["person_id"] = IntOrNull(row, DbSchema::kListingClaimsPersonId);
        object["claimant_name"] = Text(row, "claimant_name");
        object["claimant_email"] = Text(row, "claimant_email");
        object["reviewed_by_person_id"] = IntOrNull(row, DbSchema::kListingClaimsReviewedByPersonId);
    }
    return Json::Value(object);
}

int64_t DbNowUs(Transaction& transaction) {
    return std::stoll(transaction.RunSqlStatementReturningOneValue("SELECT now_us()"));
}

}  // namespace Endpoints::FeedbackJson
