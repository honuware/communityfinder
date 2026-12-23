#pragma once

#include <cstdint>

#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_common.h"

namespace TableHelpers {

// EV7 — who turned on 18+ events: a row is a yes, no row is a no. Only ever ask
// about the person who is signed in (see db_schema/adult_event_opt_ins.h).
class AdultEventOptIns {
public:
    explicit AdultEventOptIns(DatabaseHelper databaseHelper);
    AdultEventOptIns(const AdultEventOptIns&) = default;
    AdultEventOptIns& operator=(const AdultEventOptIns&) = default;
    ~AdultEventOptIns() = default;

    // READ
    bool Has(Transaction& transaction, int64_t personId) const;

    // CREATE — a second call changes nothing.
    void Add(Transaction& transaction, int64_t personId);

    // DELETE — nothing is kept. Fine when there's no row.
    void Remove(Transaction& transaction, int64_t personId);

private:
    DatabaseHelper databaseHelper_;
};

}  // namespace TableHelpers
