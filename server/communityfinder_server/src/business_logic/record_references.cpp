#include "business_logic/record_references.h"

#include <algorithm>
#include <stdexcept>

#include "util/types.h"

namespace Curation {

std::vector<ReferenceCount> CountReferences(
    Transaction& transaction,
    const DbSchema::DatabaseInfo& databaseInfo,
    std::string_view table,
    int64_t id) {
    const StringArray tables = databaseInfo.GetAllTables();
    if (std::find(tables.begin(), tables.end(), table) == tables.end()) {
        throw std::invalid_argument("There is no table " + std::string(table) + ".");
    }
    std::vector<ReferenceCount> counts;
    // The names come from the schema, never the caller, so they're safe to
    // write into the statement; the id is a parameter.
    for (const DbSchema::TableColumnPair& child :
         databaseInfo.GetForeignKeyManager().GetChildReferences(table)) {
        const std::string count = transaction.RunSqlStatementReturningOneValue(
            FormatString("SELECT count(*) FROM {table} WHERE {column} = $1",
                         { { "table", child.tableName }, { "column", child.columnName } }),
            StringFromInt(id));
        counts.push_back({ child.tableName, child.columnName, std::stoll(count) });
    }
    return counts;
}

}  // namespace Curation
