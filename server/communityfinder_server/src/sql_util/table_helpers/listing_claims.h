#pragma once

#include <cstdint>
#include <string_view>

#include "listing_target_ref.h"
#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_common.h"

namespace TableHelpers {

// CM1 §2.2 — CRUD for listing_claims. The rules (signed in, a confirmed
// email, a claimable type, the emails) are Feedback::ClaimHelper's.
//
// Domains (pin-down 10): series go to manage_events, organizations and
// service listings to manage_guide, venues to either.
class ListingClaims {
public:
    explicit ListingClaims(DatabaseHelper databaseHelper);
    ListingClaims(const ListingClaims&) = default;
    ListingClaims& operator=(const ListingClaims&) = default;
    ~ListingClaims() = default;

    // CREATE — throws on a CHECK, and on a second claim in the same live
    // status by the same person on the same listing once CreateListingClaimsIndexes has run.
    int64_t Insert(Transaction& transaction, const KeyValueTable& values);

    // READ — empty when there is no such claim.
    KeyValueTable GetById(Transaction& transaction, int64_t id) const;

    // READ — "Listings you manage": one person's claims in every status,
    // newest first.
    KeyValueTableArray ListForPerson(Transaction& transaction, int64_t personId) const;

    // READ — one person's approved claims, newest first.
    KeyValueTableArray ListApprovedForPerson(Transaction& transaction, int64_t personId) const;

    // READ — the queue: newest first, by status ("" for every status), in the
    // caller's domains.
    KeyValueTableArray ListForQueue(
        Transaction& transaction, std::string_view statusFilter, FeedbackDomains domains) const;

    // READ — how many are pending in the caller's domains.
    int64_t CountPending(Transaction& transaction, FeedbackDomains domains) const;

    // READ — the workers' emails: pending claims in the domains created after
    // createdAfterUs and at or before createdThroughUs, oldest first.
    KeyValueTableArray ListPendingSince(
        Transaction& transaction, int64_t createdAfterUs, int64_t createdThroughUs,
        FeedbackDomains domains) const;

    // READ — the one CM2 calls: does this person hold an approved claim on
    // this listing? Always false for a type that can't be claimed.
    bool HasApprovedClaim(
        Transaction& transaction, int64_t personId, const ListingTargetRef& target) const;

    // UPDATE — the claimant's edit, only while pending and only their own.
    // False when nothing matched.
    bool UpdatePending(
        Transaction& transaction, int64_t id, int64_t personId, std::string_view relationship,
        std::string_view howToVerify);

    // DELETE — the claimant withdraws a pending claim or lets go of an approved
    // one. A rejected or revoked claim stays, with the curator's note. False
    // when nothing matched.
    bool DeleteOwn(Transaction& transaction, int64_t id, int64_t personId);

    // UPDATE — a curator's decision, from one status to another (pending to
    // approved or rejected; approved to revoked). False when the claim isn't
    // in fromStatus any more, so two curators can't both decide it.
    bool Decide(
        Transaction& transaction, int64_t id, std::string_view fromStatus,
        std::string_view toStatus, int64_t reviewerId, std::string_view notes);

private:
    DatabaseHelper databaseHelper_;
};

}  // namespace TableHelpers
