#include "listing_claims.h"

#include <string>

#include "db_schema/listing_claims.h"
#include "sql_util/database_access/database_crud_helpers.h"
#include "util/types.h"

namespace TableHelpers {

namespace {

// Two boolean parameters at the named positions: may the caller see the
// events domain, and the guide domain. A venue belongs to both.
std::string DomainFilter(int eventsParam, int guideParam) {
    const std::string events = "$" + std::to_string(eventsParam) + "::BOOLEAN";
    const std::string guide = "$" + std::to_string(guideParam) + "::BOOLEAN";
    return "((" + events + " AND (series_id IS NOT NULL OR venue_id IS NOT NULL)) OR (" +
        guide + " AND (organization_id IS NOT NULL OR service_listing_id IS NOT NULL OR "
        "venue_id IS NOT NULL)))";
}

std::string BoolParam(bool value) {
    return value ? "true" : "false";
}

// Served by listing_claims_person_idx.
constexpr std::string_view kSqlListForPerson =
    "SELECT * FROM listing_claims WHERE person_id = $1 ORDER BY created_us DESC, id DESC";

constexpr std::string_view kSqlListApprovedForPerson =
    "SELECT * FROM listing_claims WHERE person_id = $1 AND status = 'approved' "
    "ORDER BY created_us DESC, id DESC";

const std::string& SqlListForQueue() {
    static const std::string sql =
        "SELECT * FROM listing_claims WHERE ($1::TEXT = '' OR status = $1::TEXT) AND " +
        DomainFilter(2, 3) + " ORDER BY created_us DESC, id DESC";
    return sql;
}

const std::string& SqlCountPending() {
    static const std::string sql =
        "SELECT count(*) FROM listing_claims WHERE status = 'pending' AND " + DomainFilter(1, 2);
    return sql;
}

const std::string& SqlListPendingSince() {
    static const std::string sql =
        "SELECT * FROM listing_claims WHERE status = 'pending' AND created_us > $1 "
        "AND created_us <= $2 AND " + DomainFilter(3, 4) + " ORDER BY created_us, id";
    return sql;
}

constexpr std::string_view kSqlUpdatePending =
    "UPDATE listing_claims SET relationship = $3, how_to_verify = $4, updated_us = now_us() "
    "WHERE id = $1 AND person_id = $2 AND status = 'pending' RETURNING id";

constexpr std::string_view kSqlDeleteOwn =
    "DELETE FROM listing_claims WHERE id = $1 AND person_id = $2 "
    "AND status IN ('pending', 'approved') RETURNING id";

constexpr std::string_view kSqlDecide =
    "UPDATE listing_claims SET status = $3, reviewed_by_person_id = $4, "
    "reviewed_us = now_us(), review_notes = $5, updated_us = now_us() "
    "WHERE id = $1 AND status = $2 RETURNING id";

}  // namespace

ListingClaims::ListingClaims(DatabaseHelper databaseHelper)
    : databaseHelper_(databaseHelper) {
}

int64_t ListingClaims::Insert(Transaction& transaction, const KeyValueTable& values) {
    return DbCrud::AddRowToTableFetchInt64PrimaryKey(
        transaction,
        databaseHelper_,
        DbSchema::kListingClaimsTable,
        values,
        { std::string(DbSchema::kDatabaseInfoDefaultNow), "NULL" });
}

KeyValueTable ListingClaims::GetById(Transaction& transaction, int64_t id) const {
    return DbCrud::GetRow(
        transaction,
        databaseHelper_,
        DbSchema::kListingClaimsTable,
        DbSchema::kListingClaimsId,
        StringFromInt(id));
}

KeyValueTableArray ListingClaims::ListForPerson(Transaction& transaction, int64_t personId) const {
    return transaction.RunSqlStatementReturningKeyValueTableArray(
        kSqlListForPerson, StringFromInt(personId));
}

KeyValueTableArray ListingClaims::ListApprovedForPerson(
    Transaction& transaction, int64_t personId) const {
    return transaction.RunSqlStatementReturningKeyValueTableArray(
        kSqlListApprovedForPerson, StringFromInt(personId));
}

KeyValueTableArray ListingClaims::ListForQueue(
    Transaction& transaction, std::string_view statusFilter, FeedbackDomains domains) const {
    return transaction.RunSqlStatementReturningKeyValueTableArray(
        SqlListForQueue(), std::string(statusFilter), BoolParam(domains.events),
        BoolParam(domains.guide));
}

int64_t ListingClaims::CountPending(Transaction& transaction, FeedbackDomains domains) const {
    return std::stoll(transaction.RunSqlStatementReturningOneValue(
        SqlCountPending(), BoolParam(domains.events), BoolParam(domains.guide)));
}

KeyValueTableArray ListingClaims::ListPendingSince(
    Transaction& transaction, int64_t createdAfterUs, int64_t createdThroughUs,
    FeedbackDomains domains) const {
    return transaction.RunSqlStatementReturningKeyValueTableArray(
        SqlListPendingSince(), StringFromInt(createdAfterUs), StringFromInt(createdThroughUs),
        BoolParam(domains.events), BoolParam(domains.guide));
}

bool ListingClaims::HasApprovedClaim(
    Transaction& transaction, int64_t personId, const ListingTargetRef& target) const {
    if (!IsClaimable(target.type)) {
        return false;
    }
    // The column comes from the enum, never from input.
    return transaction.RunSqlStatementReturningOneValue(
        "SELECT EXISTS (SELECT 1 FROM listing_claims WHERE person_id = $1 AND " +
            std::string(TargetColumn(target.type)) + " = $2 AND status = 'approved')",
        StringFromInt(personId), StringFromInt(target.id)) == "t";
}

bool ListingClaims::UpdatePending(
    Transaction& transaction, int64_t id, int64_t personId, std::string_view relationship,
    std::string_view howToVerify) {
    return !transaction.RunSqlStatementReturningOneRow(
        kSqlUpdatePending, StringFromInt(id), StringFromInt(personId), std::string(relationship),
        std::string(howToVerify)).empty();
}

bool ListingClaims::DeleteOwn(Transaction& transaction, int64_t id, int64_t personId) {
    return !transaction.RunSqlStatementReturningOneRow(
        kSqlDeleteOwn, StringFromInt(id), StringFromInt(personId)).empty();
}

bool ListingClaims::Decide(
    Transaction& transaction, int64_t id, std::string_view fromStatus,
    std::string_view toStatus, int64_t reviewerId, std::string_view notes) {
    return !transaction.RunSqlStatementReturningOneRow(
        kSqlDecide, StringFromInt(id), std::string(fromStatus), std::string(toStatus),
        StringFromInt(reviewerId), std::string(notes)).empty();
}

}  // namespace TableHelpers
