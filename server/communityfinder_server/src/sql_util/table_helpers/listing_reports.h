#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "listing_target_ref.h"
#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_common.h"

namespace TableHelpers {

// What a sender may change on their own report while it's still `new` (CM1
// pin-down 5, full CRUD). The target, page and sender stay as sent.
struct ListingReportEdit {
    std::string kind;
    std::string message;
    std::optional<int64_t> effectiveDateUs;
    std::string replyEmail;
};

// CM1 §2.1 — CRUD for listing_reports: reports, tips, owner updates and
// photo-removal requests. Validation, rate limits, the owner check and the
// emails are Feedback::ReportHelper's and the queue helper's (business_logic).
//
// "Domains" (pin-down 10): manage_events reaches events and series,
// manage_guide organizations, places, service listings and guide pages, and
// both reach venues and tips. Every queue read takes the caller's set and
// filters in SQL.
class ListingReports {
public:
    explicit ListingReports(DatabaseHelper databaseHelper);
    ListingReports(const ListingReports&) = default;
    ListingReports& operator=(const ListingReports&) = default;
    ~ListingReports() = default;

    // CREATE — throws on a CHECK (an unknown kind, a tip with a target, a
    // report without one, a date on the wrong kind, a field too long).
    int64_t Insert(Transaction& transaction, const KeyValueTable& values);

    // READ — empty when there is no such report.
    KeyValueTable GetById(Transaction& transaction, int64_t id) const;

    // READ — "Your contributions": one person's, newest first.
    KeyValueTableArray ListForPerson(Transaction& transaction, int64_t personId) const;

    // READ — the queue: newest first, filtered by status ("" for every status),
    // to the caller's domains, and to members' reports when membersOnly.
    KeyValueTableArray ListForQueue(
        Transaction& transaction, std::string_view statusFilter, FeedbackDomains domains,
        bool membersOnly, int64_t limit, int64_t offset) const;

    // READ — how many are `new` in the caller's domains, for the dashboard tile.
    int64_t CountNew(Transaction& transaction, FeedbackDomains domains) const;

    // READ — the workers' emails (pin-down 12): `new` items in the domains
    // created after createdAfterUs and at or before createdThroughUs, oldest
    // first, never photo_removal (CM3's own email has already gone).
    KeyValueTableArray ListNewSince(
        Transaction& transaction, int64_t createdAfterUs, int64_t createdThroughUs,
        FeedbackDomains domains) const;

    // UPDATE — the sender's edit, only while `new` and only their own. False
    // when nothing matched (someone else's, decided, or gone). Throws on a
    // CHECK, as Insert does.
    bool UpdateOwn(
        Transaction& transaction, int64_t id, int64_t personId, const ListingReportEdit& edit);

    // DELETE — the sender's withdrawal, only while `new`. False when nothing
    // matched.
    bool DeleteOwn(Transaction& transaction, int64_t id, int64_t personId);

    // UPDATE — a curator resolves or dismisses it. Only a `new` report can be
    // decided, so a second decision (or two curators at once) gets false.
    bool Decide(
        Transaction& transaction, int64_t id, std::string_view status, int64_t reviewerId,
        std::string_view notes, bool verifiedStamped);

    // DELETE — pin-down 13: resolved and dismissed reports decided before
    // cutoffUs. `new` ones stay whatever their age. Returns how many went.
    int64_t DeleteDecidedBefore(Transaction& transaction, int64_t cutoffUs);

private:
    DatabaseHelper databaseHelper_;
};

}  // namespace TableHelpers
