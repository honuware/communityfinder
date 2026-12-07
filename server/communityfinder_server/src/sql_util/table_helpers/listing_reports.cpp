#include "listing_reports.h"

#include <string>

#include "db_schema/listing_reports.h"
#include "sql_util/database_access/database_crud_helpers.h"
#include "util/types.h"

namespace TableHelpers {

namespace {

// The domain filter. Two boolean parameters, at the positions the statement
// names: may the caller see the events domain, and the guide domain. A venue
// and a tip belong to both (pin-down 10).
std::string DomainFilter(int eventsParam, int guideParam) {
    const std::string events = "$" + std::to_string(eventsParam) + "::BOOLEAN";
    const std::string guide = "$" + std::to_string(guideParam) + "::BOOLEAN";
    return "((" + events + " AND (event_id IS NOT NULL OR series_id IS NOT NULL OR "
        "venue_id IS NOT NULL OR kind = 'tip')) OR (" + guide +
        " AND (organization_id IS NOT NULL OR place_id IS NOT NULL OR "
        "service_listing_id IS NOT NULL OR guide_page_id IS NOT NULL OR "
        "venue_id IS NOT NULL OR kind = 'tip')))";
}

std::string BoolParam(bool value) {
    return value ? "true" : "false";
}

// Served by listing_reports_person_idx.
constexpr std::string_view kSqlListForPerson =
    "SELECT * FROM listing_reports WHERE person_id = $1 ORDER BY created_us DESC, id DESC";

const std::string& SqlListForQueue() {
    static const std::string sql =
        "SELECT * FROM listing_reports WHERE ($1::TEXT = '' OR status = $1::TEXT) "
        "AND (NOT $2::BOOLEAN OR from_member) AND " + DomainFilter(3, 4) +
        " ORDER BY created_us DESC, id DESC LIMIT $5 OFFSET $6";
    return sql;
}

const std::string& SqlCountNew() {
    static const std::string sql =
        "SELECT count(*) FROM listing_reports WHERE status = 'new' AND " + DomainFilter(1, 2);
    return sql;
}

const std::string& SqlListNewSince() {
    static const std::string sql =
        "SELECT * FROM listing_reports WHERE status = 'new' AND kind <> 'photo_removal' "
        "AND created_us > $1 AND created_us <= $2 AND " + DomainFilter(3, 4) +
        " ORDER BY created_us, id";
    return sql;
}

constexpr std::string_view kSqlUpdateOwn =
    "UPDATE listing_reports SET kind = $3, message = $4, "
    "effective_date_us = NULLIF($5, '')::BIGINT, reply_email = $6, updated_us = now_us() "
    "WHERE id = $1 AND person_id = $2 AND status = 'new' RETURNING id";

constexpr std::string_view kSqlDeleteOwn =
    "DELETE FROM listing_reports WHERE id = $1 AND person_id = $2 AND status = 'new' "
    "RETURNING id";

constexpr std::string_view kSqlDecide =
    "UPDATE listing_reports SET status = $2, reviewed_by_person_id = $3, "
    "reviewed_us = now_us(), review_notes = $4, verified_stamped = $5::BOOLEAN, "
    "updated_us = now_us() WHERE id = $1 AND status = 'new' RETURNING id";

constexpr std::string_view kSqlDeleteDecidedBefore =
    "WITH gone AS (DELETE FROM listing_reports WHERE status IN ('resolved', 'dismissed') "
    "AND reviewed_us < $1 RETURNING 1) SELECT count(*) FROM gone";

}  // namespace

ListingReports::ListingReports(DatabaseHelper databaseHelper)
    : databaseHelper_(databaseHelper) {
}

int64_t ListingReports::Insert(Transaction& transaction, const KeyValueTable& values) {
    return DbCrud::AddRowToTableFetchInt64PrimaryKey(
        transaction,
        databaseHelper_,
        DbSchema::kListingReportsTable,
        values,
        { std::string(DbSchema::kDatabaseInfoDefaultNow), "NULL" });
}

KeyValueTable ListingReports::GetById(Transaction& transaction, int64_t id) const {
    return DbCrud::GetRow(
        transaction,
        databaseHelper_,
        DbSchema::kListingReportsTable,
        DbSchema::kListingReportsId,
        StringFromInt(id));
}

KeyValueTableArray ListingReports::ListForPerson(Transaction& transaction, int64_t personId) const {
    return transaction.RunSqlStatementReturningKeyValueTableArray(
        kSqlListForPerson, StringFromInt(personId));
}

KeyValueTableArray ListingReports::ListForQueue(
    Transaction& transaction, std::string_view statusFilter, FeedbackDomains domains,
    bool membersOnly, int64_t limit, int64_t offset) const {
    return transaction.RunSqlStatementReturningKeyValueTableArray(
        SqlListForQueue(), std::string(statusFilter), BoolParam(membersOnly),
        BoolParam(domains.events), BoolParam(domains.guide), StringFromInt(limit),
        StringFromInt(offset));
}

int64_t ListingReports::CountNew(Transaction& transaction, FeedbackDomains domains) const {
    return std::stoll(transaction.RunSqlStatementReturningOneValue(
        SqlCountNew(), BoolParam(domains.events), BoolParam(domains.guide)));
}

KeyValueTableArray ListingReports::ListNewSince(
    Transaction& transaction, int64_t createdAfterUs, int64_t createdThroughUs,
    FeedbackDomains domains) const {
    return transaction.RunSqlStatementReturningKeyValueTableArray(
        SqlListNewSince(), StringFromInt(createdAfterUs), StringFromInt(createdThroughUs),
        BoolParam(domains.events), BoolParam(domains.guide));
}

bool ListingReports::UpdateOwn(
    Transaction& transaction, int64_t id, int64_t personId, const ListingReportEdit& edit) {
    const std::string effectiveDate =
        edit.effectiveDateUs ? StringFromInt(*edit.effectiveDateUs) : std::string();
    return !transaction.RunSqlStatementReturningOneRow(
        kSqlUpdateOwn, StringFromInt(id), StringFromInt(personId), edit.kind, edit.message,
        effectiveDate, edit.replyEmail).empty();
}

bool ListingReports::DeleteOwn(Transaction& transaction, int64_t id, int64_t personId) {
    return !transaction.RunSqlStatementReturningOneRow(
        kSqlDeleteOwn, StringFromInt(id), StringFromInt(personId)).empty();
}

bool ListingReports::Decide(
    Transaction& transaction, int64_t id, std::string_view status, int64_t reviewerId,
    std::string_view notes, bool verifiedStamped) {
    return !transaction.RunSqlStatementReturningOneRow(
        kSqlDecide, StringFromInt(id), std::string(status), StringFromInt(reviewerId),
        std::string(notes), BoolParam(verifiedStamped)).empty();
}

int64_t ListingReports::DeleteDecidedBefore(Transaction& transaction, int64_t cutoffUs) {
    return std::stoll(transaction.RunSqlStatementReturningOneValue(
        kSqlDeleteDecidedBefore, StringFromInt(cutoffUs)));
}

}  // namespace TableHelpers
