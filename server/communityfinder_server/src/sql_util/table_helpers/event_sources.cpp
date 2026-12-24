#include "event_sources.h"

#include "db_schema/event_sources.h"
#include "sql_util/database_access/database_crud_helpers.h"
#include "util/types.h"

namespace TableHelpers {

namespace {

constexpr std::string_view kSqlGetEnabled =
    "SELECT * FROM event_sources WHERE enabled = true ORDER BY name ASC, id ASC";

constexpr std::string_view kSqlGetByName =
    "SELECT * FROM event_sources WHERE lower(name) = lower($1) ORDER BY id ASC LIMIT 1";

}  // namespace

EventSources::EventSources(DatabaseHelper databaseHelper)
    : databaseHelper_(databaseHelper) {
}

int64_t EventSources::AddSource(Transaction& transaction, const KeyValueTable& values) {
    return DbCrud::AddRowToTableFetchInt64PrimaryKey(
        transaction,
        databaseHelper_,
        DbSchema::kEventSourcesTable,
        values,
        { std::string(DbSchema::kDatabaseInfoDefaultNow), "NULL" });
}

KeyValueTable EventSources::GetSource(Transaction& transaction, int64_t id) const {
    return DbCrud::GetRow(
        transaction,
        databaseHelper_,
        DbSchema::kEventSourcesTable,
        DbSchema::kEventSourcesId,
        StringFromInt(id));
}

KeyValueTable EventSources::GetSourceByName(
    Transaction& transaction, std::string_view name) const {
    const KeyValueTableArray rows = transaction.RunSqlStatementReturningKeyValueTableArray(
        std::string(kSqlGetByName), std::string(name));
    return rows.empty() ? KeyValueTable() : rows.front();
}

KeyValueTableArray EventSources::GetEnabledSources(Transaction& transaction) const {
    return transaction.RunSqlStatementReturningKeyValueTableArray(
        std::string(kSqlGetEnabled));
}

void EventSources::UpdateSource(
    Transaction& transaction, int64_t id, const KeyValueTable& updates) {
    KeyValueTable values = updates;
    values[std::string(DbSchema::kEventSourcesUpdatedUs)] =
        std::string(DbSchema::kDatabaseInfoDefaultNow);
    DbCrud::UpdateRow(
        transaction,
        databaseHelper_,
        DbSchema::kEventSourcesTable,
        DbSchema::kEventSourcesId,
        StringFromInt(id),
        values,
        { std::string(DbSchema::kDatabaseInfoDefaultNow), "NULL" });
}

void EventSources::TouchLastScanned(Transaction& transaction, int64_t id, int64_t nowUs) {
    DbCrud::UpdateRow(
        transaction,
        databaseHelper_,
        DbSchema::kEventSourcesTable,
        DbSchema::kEventSourcesId,
        StringFromInt(id),
        { { std::string(DbSchema::kEventSourcesLastScannedAtUs), StringFromInt(nowUs) } });
}

}  // namespace TableHelpers
