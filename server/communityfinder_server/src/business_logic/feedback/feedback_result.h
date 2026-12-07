#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace Feedback {

// CM1 — the error codes every feedback form and queue action shares, named as
// CM3's photo removal names them where they overlap. The endpoints map each to
// a status (see endpoints/feedback_response.h).

inline constexpr std::string_view kFeedbackErrorRequired = "REQUIRED";
inline constexpr std::string_view kFeedbackErrorTooLong = "TOO_LONG";
inline constexpr std::string_view kFeedbackErrorBadPage = "BAD_PAGE";
inline constexpr std::string_view kFeedbackErrorBadEmail = "BAD_EMAIL";
inline constexpr std::string_view kFeedbackErrorRateLimited = "RATE_LIMITED";
// The kind isn't one a form may send (photo_removal comes only from CM3's
// form), or an edit tries to turn a report into a tip or an owner's update.
inline constexpr std::string_view kFeedbackErrorBadKind = "BAD_KIND";
// An unknown type, a missing row, a type that can't be claimed, a tip naming
// a listing, or a report naming none.
inline constexpr std::string_view kFeedbackErrorBadTarget = "BAD_TARGET";
// "Since when?" on a kind other than closed or moved.
inline constexpr std::string_view kFeedbackErrorBadDate = "BAD_DATE";
// Not one of a claim's relationships, a decision's outcomes, or the paces.
inline constexpr std::string_view kFeedbackErrorBadValue = "BAD_VALUE";
// An owner's update or confirmation without an approved claim.
inline constexpr std::string_view kFeedbackErrorNotOwner = "NOT_OWNER";
// Already decided: the sender can no longer change or withdraw it, or a
// curator's second decision.
inline constexpr std::string_view kFeedbackErrorNotEditable = "NOT_EDITABLE";
// Signed out while the switch is off (pin-down 5), or an owner's kind signed
// out.
inline constexpr std::string_view kFeedbackErrorSignInRequired = "SIGN_IN_REQUIRED";
// Signed in, but a claim or an owner's update needs a confirmed email.
inline constexpr std::string_view kFeedbackErrorEmailNotConfirmed = "EMAIL_NOT_CONFIRMED";
// The person already has a pending or approved claim on this listing.
inline constexpr std::string_view kFeedbackErrorAlreadyClaimed = "ALREADY_CLAIMED";
// No such item, not this person's, or outside the curator's domains: the
// endpoint answers 404 either way.
inline constexpr std::string_view kFeedbackErrorNotFound = "NOT_FOUND";

struct FeedbackResult {
    bool ok = false;
    // A filled-in honeypot: ok, so the bot sees success, but nothing stored.
    bool dropped = false;
    std::string errorCode;
    std::string errorField;  // the request field, as the endpoint names it
    std::string errorMessage;
    int64_t id = 0;          // the row written or decided, on success
    // A decision's email to the sender or claimant went.
    bool emailed = false;
    // A sent report went with the sender's account, so it's under "Your
    // contributions". False when sent signed out, and for a health listing
    // (pin-down 11), so the form doesn't promise it'll be listed there.
    bool keptWithAccount = false;
};

inline FeedbackResult FeedbackFail(
    std::string_view code, std::string_view field, std::string_view message) {
    FeedbackResult result;
    result.errorCode = std::string(code);
    result.errorField = std::string(field);
    result.errorMessage = std::string(message);
    return result;
}

inline FeedbackResult FeedbackOk(int64_t id = 0) {
    FeedbackResult result;
    result.ok = true;
    result.id = id;
    return result;
}

}  // namespace Feedback
