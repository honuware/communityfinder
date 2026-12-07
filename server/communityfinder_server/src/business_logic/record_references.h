#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "sql_util/database_access/transaction.h"
#include "sql_util/schema/database_info.h"

// AD1 review: what still points at a record. Every foreign key cascades
// (honuware's DDL), so deleting a venue would delete its events too. The admin
// portal's editors read these counts before a delete and refuse while anything
// that would go with it is there. Counted here, with the server's reach,
// because a curator can't read every table that points at their records (an
// events curator can't read the guide's venue profiles, which point at venues).
namespace Curation {

// The rows of one referencing column that point at the record.
struct ReferenceCount {
    std::string table;
    std::string column;
    int64_t count = 0;
};

// One entry for every foreign key in the schema that points at `table`, in the
// schema's order, with how many rows point at `id`. Throws
// std::invalid_argument for a table the schema doesn't have.
std::vector<ReferenceCount> CountReferences(
    Transaction& transaction,
    const DbSchema::DatabaseInfo& databaseInfo,
    std::string_view table,
    int64_t id);

}  // namespace Curation
