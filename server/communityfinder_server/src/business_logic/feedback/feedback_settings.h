#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "business_logic/app_secret_keys.h"
#include "sql_util/database_access/transaction.h"
#include "util/secrets/secrets_helper.h"

namespace Feedback {

// CM1 §3.8 — the feedback settings an admin changes on Site settings
// (/api/admin/feedback/settings). They live in config_secrets (keys in
// business_logic/app_secret_keys.h, seeded defaults in app_secret_values.cpp),
// as the gallery cap does. A missing or malformed value reads as the default,
// so an older database without the rows still works. Each setting's API name
// is its config_secrets key.

// One whole-number setting: its name, its default and allowed range
// (inclusive), and the error naming it.
struct FeedbackNumberSetting {
    std::string_view field;
    int64_t defaultValue = 0;
    int64_t min = 0;
    int64_t max = 0;
    std::string_view errorCode;
};

// Pin-down 13: how long decided reports and tips are kept, in days.
inline constexpr FeedbackNumberSetting kFeedbackKeepDaysRange{
    Secrets::kFeedbackKeepDays, 365, 30, 1825, "KEEP_DAYS_OUT_OF_RANGE" };
// Pin-down 4: the longest message the form takes.
inline constexpr FeedbackNumberSetting kFeedbackMessageMaxLengthRange{
    Secrets::kFeedbackMessageMaxLength, 2000, 200, 5000, "MESSAGE_MAX_LENGTH_OUT_OF_RANGE" };
// Pin-down 6: the hourly limits.
inline constexpr FeedbackNumberSetting kFeedbackSignedOutVisitorHourlyRange{
    Secrets::kFeedbackSignedOutVisitorHourly, 5, 1, 50, "SIGNED_OUT_VISITOR_HOURLY_OUT_OF_RANGE" };
inline constexpr FeedbackNumberSetting kFeedbackSignedOutSiteHourlyRange{
    Secrets::kFeedbackSignedOutSiteHourly, 60, 10, 1000, "SIGNED_OUT_SITE_HOURLY_OUT_OF_RANGE" };
inline constexpr FeedbackNumberSetting kFeedbackMemberHourlyRange{
    Secrets::kFeedbackMemberHourly, 20, 1, 100, "MEMBER_HOURLY_OUT_OF_RANGE" };

// Pin-down 5: "Accept reports and tips from people who aren't signed in".
inline constexpr bool kFeedbackAcceptSignedOutDefault = true;

struct FeedbackSettings {
    int64_t keepDays = kFeedbackKeepDaysRange.defaultValue;
    bool acceptSignedOut = kFeedbackAcceptSignedOutDefault;
    int64_t messageMaxLength = kFeedbackMessageMaxLengthRange.defaultValue;
    int64_t signedOutVisitorHourly = kFeedbackSignedOutVisitorHourlyRange.defaultValue;
    int64_t signedOutSiteHourly = kFeedbackSignedOutSiteHourlyRange.defaultValue;
    int64_t memberHourly = kFeedbackMemberHourlyRange.defaultValue;
};

// Absent = leave it as it is.
struct FeedbackSettingsUpdate {
    std::optional<int64_t> keepDays;
    std::optional<bool> acceptSignedOut;
    std::optional<int64_t> messageMaxLength;
    std::optional<int64_t> signedOutVisitorHourly;
    std::optional<int64_t> signedOutSiteHourly;
    std::optional<int64_t> memberHourly;
};

struct SaveFeedbackSettingsResult {
    bool ok = false;
    std::string errorCode;
    // On an …_OUT_OF_RANGE, the field's API name.
    std::string field;
    // The settings as they read after the save (on success).
    FeedbackSettings settings;
};

FeedbackSettings LoadFeedbackSettings(Secrets::SecretsHelper& secrets, Transaction& transaction);

// Writes the fields present in `update`. Any out-of-range value writes nothing
// at all, and the result names the first one.
SaveFeedbackSettingsResult SaveFeedbackSettings(
    Secrets::SecretsHelper& secrets, Transaction& transaction, const FeedbackSettingsUpdate& update);

}  // namespace Feedback
