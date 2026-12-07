#include "business_logic/feedback/feedback_settings.h"

#include <charconv>
#include <utility>
#include <vector>

#include "business_logic/app_secret_keys.h"
#include "util/types.h"

namespace Feedback {

namespace {

constexpr std::string_view kStoredTrue = "true";
constexpr std::string_view kStoredFalse = "false";

bool InRange(int64_t value, const FeedbackNumberSetting& setting) {
    return value >= setting.min && value <= setting.max;
}

// The whole string must be a number: " 30" and "30x" are junk, not 30.
int64_t ReadNumber(Secrets::SecretsHelper& secrets, Transaction& transaction,
                   const FeedbackNumberSetting& setting) {
    const std::string stored = secrets.LookupSecret(transaction, setting.field);
    int64_t value = 0;
    const char* end = stored.data() + stored.size();
    auto [parsedTo, error] = std::from_chars(stored.data(), end, value);
    if (stored.empty() || error != std::errc() || parsedTo != end || !InRange(value, setting)) {
        return setting.defaultValue;
    }
    return value;
}

}  // namespace

FeedbackSettings LoadFeedbackSettings(Secrets::SecretsHelper& secrets, Transaction& transaction) {
    FeedbackSettings settings;
    settings.keepDays = ReadNumber(secrets, transaction, kFeedbackKeepDaysRange);
    settings.messageMaxLength = ReadNumber(secrets, transaction, kFeedbackMessageMaxLengthRange);
    settings.signedOutVisitorHourly =
        ReadNumber(secrets, transaction, kFeedbackSignedOutVisitorHourlyRange);
    settings.signedOutSiteHourly = ReadNumber(secrets, transaction, kFeedbackSignedOutSiteHourlyRange);
    settings.memberHourly = ReadNumber(secrets, transaction, kFeedbackMemberHourlyRange);
    // Only "true" or "false" counts; anything else reads as the default (on).
    const std::string accept = secrets.LookupSecret(transaction, Secrets::kFeedbackAcceptSignedOut);
    if (accept == kStoredTrue) {
        settings.acceptSignedOut = true;
    } else if (accept == kStoredFalse) {
        settings.acceptSignedOut = false;
    }
    return settings;
}

SaveFeedbackSettingsResult SaveFeedbackSettings(
    Secrets::SecretsHelper& secrets, Transaction& transaction, const FeedbackSettingsUpdate& update) {
    const std::vector<std::pair<const FeedbackNumberSetting*, std::optional<int64_t>>> numbers = {
        { &kFeedbackKeepDaysRange, update.keepDays },
        { &kFeedbackMessageMaxLengthRange, update.messageMaxLength },
        { &kFeedbackSignedOutVisitorHourlyRange, update.signedOutVisitorHourly },
        { &kFeedbackSignedOutSiteHourlyRange, update.signedOutSiteHourly },
        { &kFeedbackMemberHourlyRange, update.memberHourly },
    };

    SaveFeedbackSettingsResult result;
    for (const auto& [setting, value] : numbers) {
        if (value && !InRange(*value, *setting)) {
            result.errorCode = std::string(setting->errorCode);
            result.field = std::string(setting->field);
            return result;
        }
    }
    for (const auto& [setting, value] : numbers) {
        if (value) {
            secrets.AddSecret(transaction, setting->field, StringFromInt(*value));
        }
    }
    if (update.acceptSignedOut) {
        secrets.AddSecret(transaction, Secrets::kFeedbackAcceptSignedOut,
                          *update.acceptSignedOut ? kStoredTrue : kStoredFalse);
    }
    result.ok = true;
    result.settings = LoadFeedbackSettings(secrets, transaction);
    return result;
}

}  // namespace Feedback
