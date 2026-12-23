#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "business_logic/feedback/feedback_result.h"
#include "business_logic/feedback/listing_target.h"
#include "business_logic/feedback/visitor_rate_limiter.h"
#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_common.h"

class Transaction;

namespace Secrets {
class SecretsHelper;
}

namespace Feedback {

// CM1 §3.3 — reports and tips from the public forms, and the sender's own
// "Your contributions" list. A report is a lead, not an edit (pin-down 1):
// nothing here changes a listing.

inline constexpr size_t kReportPagePathMaxLength = 300;
inline constexpr size_t kReportPageTitleMaxLength = 200;
inline constexpr size_t kReportReplyEmailMaxLength = 254;

// What a form sends. Text is trimmed before it's checked.
struct ReportRequest {
    std::string kind;
    // Both empty/0 for a tip.
    std::string targetType;
    int64_t targetId = 0;
    std::string pagePath;
    std::string pageTitle;
    std::string message;
    // "Since when?", closed and moved only.
    std::optional<int64_t> effectiveDateUs;
    std::string replyEmail;  // optional
    std::string website;     // the honeypot: only a bot fills it in
};

// Who's sending.
struct ReportSender {
    // Signed in, or not.
    std::optional<int64_t> personId;
    // The client IP for the signed-out limit. Counted in memory, never stored.
    std::string visitor;
};

// The two limiters (pin-down 6). The endpoint passes the shared ones.
struct ReportLimiters {
    VisitorRateLimiter& signedOut;
    VisitorRateLimiter& member;
};

// What the sender may change (pin-down 5, full CRUD while `new`).
struct ReportEditRequest {
    std::string kind;
    std::string message;
    std::optional<int64_t> effectiveDateUs;
    std::string replyEmail;
};

class ReportHelper {
public:
    explicit ReportHelper(DatabaseHelper databaseHelper);

    // In this order: the honeypot; signed out while the switch is off; the
    // checks; the owner kinds' claim; the rate limit; the insert, with
    // person_id left empty for a health listing (pin-down 11).
    FeedbackResult Submit(
        Transaction& transaction,
        Secrets::SecretsHelper& secrets,
        ReportRequest request,
        const ReportSender& sender,
        ReportLimiters limiters,
        int64_t nowUs);

    // The sender's edit, only their own and only while `new`. The kind may
    // change within its group (the four report kinds, or the two owner kinds),
    // never to or from a tip.
    FeedbackResult UpdateOwn(
        Transaction& transaction,
        Secrets::SecretsHelper& secrets,
        int64_t personId,
        int64_t reportId,
        ReportEditRequest edit);

    // The sender withdraws their own, only while `new`.
    FeedbackResult DeleteOwn(Transaction& transaction, int64_t personId, int64_t reportId);

    // "Your contributions": the person's reports and tips, newest first, each
    // with target_type, target_id, target_name and target_path added. Health
    // reports never appear: they were never tied to the account. What
    // MayBeNamedTo withholds has a "" name and path.
    KeyValueTableArray ListOwn(
        Transaction& transaction, Secrets::SecretsHelper& secrets, int64_t personId) const;

    // True when the person holds an approved claim on the target, or (for an
    // event) on its series (pin-down 8).
    bool IsOwner(Transaction& transaction, int64_t personId, const ListingTarget& target) const;

private:
    DatabaseHelper databaseHelper_;
};

// The row with what the pages show about its target added: target_type,
// target_id, target_name and target_path ("" for a tip). For the queue, whose
// curators may see every listing; a member's own lists use
// WithTargetFieldsFor.
KeyValueTable WithTargetFields(
    Transaction& transaction, DatabaseHelper databaseHelper, KeyValueTable row);

// EV7: whether what we send this person (nullopt: nobody signed in) may carry
// the listing's title and address. Anyone can report or claim a listing by its
// id, so an 18+ event or series the site isn't showing is named only to someone
// whose claim on it is approved.
bool MayBeNamedTo(
    Transaction& transaction, DatabaseHelper databaseHelper, Secrets::SecretsHelper& secrets,
    std::optional<int64_t> personId, const ListingTarget& target);

// WithTargetFields for the person's own list: target_name and target_path are
// "" when MayBeNamedTo says no, and target_withheld is "t", since a listing
// that has been removed has neither.
KeyValueTable WithTargetFieldsFor(
    Transaction& transaction, DatabaseHelper databaseHelper, Secrets::SecretsHelper& secrets,
    int64_t personId, KeyValueTable row);

}  // namespace Feedback
