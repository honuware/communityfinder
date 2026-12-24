#include "adult_event_opt_ins.h"

#include <string_view>

#include "util/types.h"

namespace TableHelpers {

namespace {

constexpr std::string_view kSqlHas =
    "SELECT count(*) FROM adult_event_opt_ins WHERE person_id = $1";

// The UNIQUE on person_id is the conflict target.
constexpr std::string_view kSqlAdd =
    "INSERT INTO adult_event_opt_ins (person_id) VALUES ($1) ON CONFLICT (person_id) DO NOTHING";

constexpr std::string_view kSqlRemove = "DELETE FROM adult_event_opt_ins WHERE person_id = $1";

}  // namespace

AdultEventOptIns::AdultEventOptIns(DatabaseHelper databaseHelper)
    : databaseHelper_(databaseHelper) {
}

bool AdultEventOptIns::Has(Transaction& transaction, int64_t personId) const {
    return transaction.RunSqlStatementReturningOneValue(kSqlHas, StringFromInt(personId)) != "0";
}

void AdultEventOptIns::Add(Transaction& transaction, int64_t personId) {
    transaction.RunSqlStatement(kSqlAdd, StringFromInt(personId));
}

void AdultEventOptIns::Remove(Transaction& transaction, int64_t personId) {
    transaction.RunSqlStatement(kSqlRemove, StringFromInt(personId));
}

}  // namespace TableHelpers
