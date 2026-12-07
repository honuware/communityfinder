#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "business_logic/feedback/claim_helper.h"
#include "business_logic/feedback/feedback_result.h"
#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_common.h"
#include "util/mail/mail_helper.h"

class Transaction;

namespace Secrets {
class SecretsHelper;
}

namespace Feedback {

// CM1 §3.5 — the curators' queue on /admin/feedback. Every read and decision
// is limited to the worker's domains (pin-down 10); the server filters, the
// page shows what it's given.

// A curator's decisions on a report.
inline constexpr std::string_view kReportOutcomeResolved = "resolved";
inline constexpr std::string_view kReportOutcomeDismissed = "dismissed";

// A curator's notes on a decision; the database's own message limit.
inline constexpr size_t kReviewNotesMaxLength = 5000;

// The field ListReports adds to each row: "t" when "let them know" has someone
// to tell, else "f".
inline constexpr std::string_view kReportCanNotifyField = "can_notify";

struct ResolveRequest {
    std::string outcome;  // resolved | dismissed
    std::string notes;
    // "I checked the facts: mark the listing verified today" (pin-down 9).
    // Never on a dismissal.
    bool stampVerified = false;
    // "Let them know": email the sender, if there's an address to reach.
    bool notify = false;
};

// A tip a curator adds by hand (OQ10).
struct HandTipRequest {
    std::string source;  // newsletter | email
    std::string message;
    std::string replyEmail;  // optional: who to tell when it's done
};

struct FeedbackSummary {
    int64_t newReports = 0;
    int64_t pendingClaims = 0;
};

class FeedbackQueueHelper {
public:
    explicit FeedbackQueueHelper(DatabaseHelper databaseHelper);

    // Reports and tips: newest first, filtered by status ("" for all) and to
    // members' when asked, each with its target's type, id, name and page,
    // and kReportCanNotifyField.
    KeyValueTableArray ListReports(
        Transaction& transaction, const FeedbackWorker& worker, std::string_view statusFilter,
        bool membersOnly, int64_t limit, int64_t offset) const;

    // Whether "let them know" has someone to tell: the address they gave, or
    // their account's confirmed one. A member's report about a health
    // listing has neither (pin-down 11), so the queue doesn't offer it.
    bool CanNotify(Transaction& transaction, const KeyValueTable& report) const;

    // Claims: newest first, by status ("" for all), each with its target and
    // the claimant's name and email (the curator checks the email's domain).
    KeyValueTableArray ListClaims(
        Transaction& transaction, const FeedbackWorker& worker, std::string_view statusFilter) const;

    // Resolves or dismisses a `new` report: stamps the listing verified when
    // asked (never on a dismissal; a no-op for an event), and emails the
    // sender when asked and possible. NOT_FOUND outside the worker's domains;
    // NOT_EDITABLE once decided. A failed email leaves the decision standing,
    // raises an admin alert, and comes back as emailed = false.
    FeedbackResult Resolve(
        Transaction& transaction,
        Secrets::SecretsHelper& secrets,
        const ::Mail::MailHelperPtr& mailHelper,
        int64_t reportId,
        ResolveRequest request,
        const FeedbackWorker& worker,
        int64_t nowUs);

    // OQ10: a tip that came by newsletter reply or email, added by hand.
    FeedbackResult AddHandTip(
        Transaction& transaction, const FeedbackWorker& worker, HandTipRequest request);

    // The dashboard tile: what's waiting in the worker's domains.
    FeedbackSummary Summary(Transaction& transaction, const FeedbackWorker& worker) const;

private:
    DatabaseHelper databaseHelper_;
};

// The "we looked" email (pin-down 9): only that we looked and what we did, in
// the curator's words. Everything from the database is HTML-escaped.
struct LookedEmail {
    std::string subject;
    std::string bodyHtml;  // already NormalizeCrLf'd
};
LookedEmail RenderLookedEmail(
    bool isTip, std::string_view outcome, std::string_view listingName, std::string_view notes,
    std::string_view siteName);

}  // namespace Feedback
