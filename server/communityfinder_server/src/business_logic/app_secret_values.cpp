#include "business_logic/app_secret_values.h"

#include "business_logic/app_secret_keys.h"
#include "util/secrets/secret_keys.h"

namespace App {
namespace {

// --- Brand default values for FRAMEWORK keys ---
// The keys live in util/secrets/secret_keys.h (framework), but their default
// values are CommunityFinder-specific, so the app supplies them here (Phase
// 1.3). Consumers MUST look them up via SecretsHelper (e.g.
// ::Mail::LoadSenderAddress) — never use the constant as the value.
inline constexpr std::string_view kMailSenderNameValue = "CommunityFinder";
// The dedicated Gmail sender account for CommunityFinder. mailio authenticates to
// Gmail using this address as the SMTP username, so it MUST match the account the
// app password (HONUWARE_MAIL_APP_PASSWORD, seeded in create_database) belongs to
// — a mismatch is the "Mail sender rejection" 400 on /api/register. Not a secret
// (it appears in every outbound From header); the password is the secret and stays
// in the environment. Production moves to a verified-domain sender (SES).
inline constexpr std::string_view kMailSenderAddressValue = "community.finder.seattle@gmail.com";
inline constexpr std::string_view kMailActivationEmailSubjectValue = "CommunityFinder Account Activation";
inline constexpr std::string_view kAdminAlertsDigestSubjectValue = "CommunityFinder Admin Alerts Digest";
// Dev URLs. Production addresses are still TBD; both build modes currently point
// at the local dev server (app server on 18081, `ng serve` on 4201). Introduce
// a real production branch here once the prod hostname is decided.
#ifdef _DEBUG
inline constexpr std::string_view kWebsiteAddressValue = "http://localhost:18081/";
inline constexpr std::string_view kWebsiteAddressLoginValue = "http://localhost:4201/";
#else
inline constexpr std::string_view kWebsiteAddressValue = "http://localhost:18081/";
inline constexpr std::string_view kWebsiteAddressLoginValue = "http://localhost:4201/";
#endif

// --- Default values for APP-owned domain keys ---
// EV3's submission settings. They must match the defaults in
// business_logic/events/submission_settings.h, which a missing row reads as
// (SubmissionSettingsTest.AppSecretDefaultsMatchTheCodeDefaults pins it).
inline constexpr std::string_view kEventSubmissionMaxPendingDatesValue = "10";
inline constexpr std::string_view kEventSubmissionMaxPerDayValue = "5";
inline constexpr std::string_view kEventSubmissionsPausedValue = "false";
// EV4 §10's past-events settings. They must match the defaults in
// business_logic/events/past_event_settings.h
// (PastEventSettingsTest.AppSecretDefaultsMatchTheCodeDefaults pins it).
inline constexpr std::string_view kArchivedEventsVisibleDaysValue = "365";
inline constexpr std::string_view kEventsShowPastByDefaultValue = "false";
// EV7's switch. It must match the default in
// business_logic/events/adult_event_settings.h
// (AdultEventSettingsTest.AppSecretDefaultMatchesTheCodeDefault pins it).
inline constexpr std::string_view kAdultEventsListedValue = "false";
// CM3's gallery cap. It must match the default in
// business_logic/events/gallery_settings.h
// (GallerySettingsTest.AppSecretDefaultMatchesTheCodeDefault pins it).
inline constexpr std::string_view kEventGalleryMaxPhotosValue = "12";
// CM1's feedback settings. They must match the defaults in
// business_logic/feedback/feedback_settings.h
// (FeedbackSettingsTest.AppSecretDefaultsMatchTheCodeDefaults pins it).
inline constexpr std::string_view kFeedbackKeepDaysValue = "365";
inline constexpr std::string_view kFeedbackAcceptSignedOutValue = "true";
inline constexpr std::string_view kFeedbackMessageMaxLengthValue = "2000";
inline constexpr std::string_view kFeedbackSignedOutVisitorHourlyValue = "5";
inline constexpr std::string_view kFeedbackSignedOutSiteHourlyValue = "60";
inline constexpr std::string_view kFeedbackMemberHourlyValue = "20";

// --- CommunityFinder's values for framework-defaulted keys ---
// CM3 OQ10: the largest photo get_scaled_photo serves. honuware defaults it to
// 800×800, which cut the 1200×630 event hero to 800×420 and the 1600×1200
// gallery full view to 800×600. 1600×1200 lets both come out whole; the cost is
// more stored scaled copies, which EV4's cleanup job already prunes.
inline constexpr std::string_view kImageMaxPublicScaledWidthValue = "1600";
inline constexpr std::string_view kImageMaxPublicScaledHeightValue = "1200";

}  // namespace

void FillInAppSecretDefaults(
    std::function<void(std::string_view, std::string_view)> addSecret) {
    // Brand values for framework keys.
    addSecret(Secrets::kMailSenderName, kMailSenderNameValue);
    addSecret(Secrets::kMailSenderAddress, kMailSenderAddressValue);
    addSecret(Secrets::kMailActivationEmailSubject, kMailActivationEmailSubjectValue);
    addSecret(Secrets::kAdminAlertsDigestSubject, kAdminAlertsDigestSubjectValue);
    addSecret(Secrets::kWebsiteAddress, kWebsiteAddressValue);
    addSecret(Secrets::kWebsiteAddressLogin, kWebsiteAddressLoginValue);

    // App-owned domain keys.
    addSecret(Secrets::kEventSubmissionMaxPendingDates, kEventSubmissionMaxPendingDatesValue);
    addSecret(Secrets::kEventSubmissionMaxPerDay, kEventSubmissionMaxPerDayValue);
    addSecret(Secrets::kEventSubmissionsPaused, kEventSubmissionsPausedValue);
    addSecret(Secrets::kArchivedEventsVisibleDays, kArchivedEventsVisibleDaysValue);
    addSecret(Secrets::kEventsShowPastByDefault, kEventsShowPastByDefaultValue);
    addSecret(Secrets::kAdultEventsListed, kAdultEventsListedValue);
    addSecret(Secrets::kEventGalleryMaxPhotos, kEventGalleryMaxPhotosValue);
    addSecret(Secrets::kFeedbackKeepDays, kFeedbackKeepDaysValue);
    addSecret(Secrets::kFeedbackAcceptSignedOut, kFeedbackAcceptSignedOutValue);
    addSecret(Secrets::kFeedbackMessageMaxLength, kFeedbackMessageMaxLengthValue);
    addSecret(Secrets::kFeedbackSignedOutVisitorHourly, kFeedbackSignedOutVisitorHourlyValue);
    addSecret(Secrets::kFeedbackSignedOutSiteHourly, kFeedbackSignedOutSiteHourlyValue);
    addSecret(Secrets::kFeedbackMemberHourly, kFeedbackMemberHourlyValue);

    // NOTE: site_logo_url (Secrets::kSiteLogoUrl) is intentionally NOT registered
    // here — the framework owns it and already defaults it to "" (empty) in
    // util/secrets/secret_values.cpp. Registering it app-side too would violate
    // the framework/app "no overlap" invariant.
}

void FillInAppSecretDefaultsString(
    std::function<void(const std::string&, const std::string&)> addSecret) {
    FillInAppSecretDefaults(
        [&](std::string_view key, std::string_view value) {
            addSecret(std::string(key), std::string(value));
        });
}

void FillInFrameworkSecretOverrides(
    std::function<void(std::string_view, std::string_view)> overrideSecret) {
    overrideSecret(Secrets::kImageMaxPublicScaledWidth, kImageMaxPublicScaledWidthValue);
    overrideSecret(Secrets::kImageMaxPublicScaledHeight, kImageMaxPublicScaledHeightValue);
}

void FillInFrameworkSecretOverridesString(
    std::function<void(const std::string&, const std::string&)> overrideSecret) {
    FillInFrameworkSecretOverrides(
        [&](std::string_view key, std::string_view value) {
            overrideSecret(std::string(key), std::string(value));
        });
}

}  // namespace App
