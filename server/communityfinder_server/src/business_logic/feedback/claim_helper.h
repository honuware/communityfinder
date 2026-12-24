#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "business_logic/feedback/feedback_result.h"
#include "business_logic/feedback/listing_target.h"
#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_common.h"
#include "util/mail/mail_helper.h"

class Transaction;

namespace Secrets {
class SecretsHelper;
}

namespace Feedback {

// CM1 §3.4 — "this is mine" (pin-down 8). A signed-in member with a confirmed
// email claims a venue, organization, service listing or series (OQ5); a
// curator checks it their own way, writes what they checked (OQ7), and
// decides. The claimant gets an email either way. An approved claim changes
// no listing and shows no public badge (OQ6).

inline constexpr size_t kClaimHowToVerifyMaxLength = 1000;

// A curator's decisions.
inline constexpr std::string_view kClaimDecisionApprove = "approve";
inline constexpr std::string_view kClaimDecisionReject = "reject";
inline constexpr std::string_view kClaimDecisionRevoke = "revoke";

struct ClaimRequest {
    std::string targetType;
    int64_t targetId = 0;
    std::string relationship;
    std::string howToVerify;
};

// A curator and the domains their permissions reach (pin-down 10).
struct FeedbackWorker {
    int64_t personId = 0;
    FeedbackDomains domains;
};

class ClaimHelper {
public:
    explicit ClaimHelper(DatabaseHelper databaseHelper);

    // Signed in (the endpoint's 401), a confirmed email, a claimable listing
    // that exists, a known relationship, and no live claim on it already.
    FeedbackResult Submit(Transaction& transaction, int64_t personId, ClaimRequest request);

    // The claimant's edit, only while pending.
    FeedbackResult UpdateOwn(
        Transaction& transaction, int64_t personId, int64_t claimId, std::string relationship,
        std::string howToVerify);

    // The claimant withdraws a pending claim or lets go of an approved one.
    FeedbackResult DeleteOwn(Transaction& transaction, int64_t personId, int64_t claimId);

    // "Listings you manage": every claim of theirs, newest first, with
    // target_type, target_id, target_name and target_path added; the last two
    // are "" for a listing MayBeNamedTo (report_helper.h) withholds.
    KeyValueTableArray ListOwn(
        Transaction& transaction, Secrets::SecretsHelper& secrets, int64_t personId) const;

    // A curator approves or rejects a pending claim, or revokes an approved
    // one, with notes, and the claimant is emailed. NOT_FOUND outside the
    // curator's domains; NOT_EDITABLE when it's no longer in the state the
    // decision needs; ALREADY_CLAIMED when approving a claim whose claimant
    // already has an approved one on that listing. The decision stands if the email fails: `emailed` says
    // whether it went, and a failure is logged and raised as an admin alert.
    FeedbackResult Review(
        Transaction& transaction,
        Secrets::SecretsHelper& secrets,
        const ::Mail::MailHelperPtr& mailHelper,
        int64_t claimId,
        std::string_view decision,
        std::string notes,
        const FeedbackWorker& reviewer);

private:
    DatabaseHelper databaseHelper_;
};

// The claimant's email for a decision ("approve", "reject" or "revoke").
// Everything from the database is HTML-escaped; links are `siteUrl` + path.
struct ClaimEmail {
    std::string subject;
    std::string bodyHtml;  // already NormalizeCrLf'd
};
ClaimEmail RenderClaimEmail(
    std::string_view decision, std::string_view firstName, std::string_view listingName,
    std::string_view listingPath, std::string_view notes, std::string_view siteName,
    std::string_view siteUrl);

}  // namespace Feedback
