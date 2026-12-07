#include "endpoints/feedback_json.h"

#include <optional>
#include <string>

#include <gtest/gtest.h>

#include "business_logic/feedback/feedback_result.h"
#include "db_schema/listing_claims.h"
#include "db_schema/listing_reports.h"

// CM1 §4 — what the feedback routes share: the body reader, the refusals, and
// the two views of a report and a claim.
namespace Endpoints::FeedbackJson {
namespace {

Json::Value BodyOf(const crow::response& resp) {
    return Json::Value::FromText(resp.body);
}

TEST(FeedbackJsonTest, TheReaderTakesEachTypeAndLeavesWhatIsAbsentAlone) {
    BodyReader reader(R"({"kind": "closed", "target_id": 7, "notify": true, "effective_date_us": null})");
    std::string kind;
    int64_t targetId = 0;
    bool notify = false;
    std::optional<int64_t> date = 5;
    std::string missing = "kept";
    reader.String("kind", kind);
    reader.Int("target_id", targetId);
    reader.Bool("notify", notify);
    reader.OptionalInt("effective_date_us", date);
    reader.String("missing", missing);
    EXPECT_TRUE(reader.Ok()) << reader.Problem();
    EXPECT_EQ(kind, "closed");
    EXPECT_EQ(targetId, 7);
    EXPECT_TRUE(notify);
    ASSERT_TRUE(date.has_value());
    EXPECT_EQ(*date, 5);  // null is "not given"
    EXPECT_EQ(missing, "kept");
    EXPECT_TRUE(reader.Has("kind"));
    EXPECT_FALSE(reader.Has("effective_date_us"));
    EXPECT_FALSE(reader.Has("missing"));
}

TEST(FeedbackJsonTest, TheFirstWrongTypeIsNamedAndTheRestSkipped) {
    BodyReader reader(R"({"target_id": "seven", "kind": 3})");
    int64_t targetId = 0;
    std::string kind = "unchanged";
    reader.Int("target_id", targetId);
    reader.String("kind", kind);
    EXPECT_FALSE(reader.Ok());
    EXPECT_EQ(reader.Field(), "target_id");
    EXPECT_EQ(kind, "unchanged");
    const crow::response refused = reader.Refusal();
    EXPECT_EQ(refused.code, 400);
    EXPECT_EQ(BodyOf(refused)["field"].Get<std::string>(), "target_id");
}

TEST(FeedbackJsonTest, ABodyThatIsNotAnObjectIsABadRequest) {
    for (const std::string text : { "not json", "[1, 2]", "", "\"text\"" }) {
        BodyReader reader(text);
        EXPECT_FALSE(reader.Ok()) << text;
        EXPECT_TRUE(reader.Field().empty()) << text;
        EXPECT_EQ(reader.Refusal().code, 400) << text;
    }
}

TEST(FeedbackJsonTest, EachRefusalHasItsStatusAndCarriesItsCode) {
    const struct {
        std::string_view code;
        int status;
    } cases[] = {
        { Feedback::kFeedbackErrorSignInRequired, 401 },
        { Feedback::kFeedbackErrorEmailNotConfirmed, 403 },
        { Feedback::kFeedbackErrorNotOwner, 403 },
        { Feedback::kFeedbackErrorNotFound, 404 },
        { Feedback::kFeedbackErrorRateLimited, 429 },
        { Feedback::kFeedbackErrorTooLong, 400 },
        { Feedback::kFeedbackErrorNotEditable, 400 },
    };
    for (const auto& testCase : cases) {
        const crow::response resp = Refusal(Feedback::FeedbackFail(testCase.code, "message", "Too much"));
        EXPECT_EQ(resp.code, testCase.status) << testCase.code;
        EXPECT_EQ(BodyOf(resp)["error_code"].Get<std::string>(), testCase.code);
        EXPECT_EQ(BodyOf(resp)["field"].Get<std::string>(), "message");
    }
    // No field, no "field".
    const Json::Value body = BodyOf(Refusal(Feedback::FeedbackFail(Feedback::kFeedbackErrorNotFound, "", "Gone")));
    const Json::Value* field = nullptr;
    EXPECT_FALSE(body.HasChild("field", &field));
}

TEST(FeedbackJsonTest, OnlyTheCuratorsViewShowsTheReviewAndTheClaimant) {
    const KeyValueTable report = {
        { std::string(DbSchema::kListingReportsId), "12" },
        { std::string(DbSchema::kListingReportsKind), "closed" },
        { std::string(DbSchema::kListingReportsFromMember), "t" },
        { std::string(DbSchema::kListingReportsEffectiveDateUs), "" },
        { std::string(DbSchema::kListingReportsReviewNotes), "Checked their site." },
        { "target_type", "venue" },
        { "target_id", "4" },
    };
    const Json::Value own = ReportJson(report, false);
    EXPECT_EQ(own["id"].Get<int64_t>(), 12);
    EXPECT_TRUE(own["from_member"].Get<bool>());
    EXPECT_FALSE(own["from_owner"].Get<bool>());
    EXPECT_TRUE(own["effective_date_us"].IsNull());
    EXPECT_EQ(own["target_id"].Get<int64_t>(), 4);
    const Json::Value* notes = nullptr;
    EXPECT_FALSE(own.HasChild("review_notes", &notes));
    EXPECT_EQ(ReportJson(report, true)["review_notes"].Get<std::string>(), "Checked their site.");

    const KeyValueTable claim = {
        { std::string(DbSchema::kListingClaimsId), "3" },
        { std::string(DbSchema::kListingClaimsReviewNotes), "Their email is at the bar's domain." },
        { "claimant_email", "owner@example.com" },
    };
    const Json::Value claimant = ClaimJson(claim, false);
    // The claimant hears what the curator checked.
    EXPECT_EQ(claimant["review_notes"].Get<std::string>(), "Their email is at the bar's domain.");
    const Json::Value* email = nullptr;
    EXPECT_FALSE(claimant.HasChild("claimant_email", &email));
    EXPECT_EQ(ClaimJson(claim, true)["claimant_email"].Get<std::string>(), "owner@example.com");
}

}  // namespace
}  // namespace Endpoints::FeedbackJson
