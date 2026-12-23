#pragma once

#include <string_view>

namespace TableHelpers {

// SQL for the ids one person's rows may be under: their own account's ($1), and
// every account an admin has merged into it (honuware's person_merges), however
// many merges back.
//
// honuware's merge moves the rows of every foreign key to people. A column that
// is a plain id on purpose (EV1 OQ8 (e): deleting an account must not delete the
// events it entered) isn't one, so the merge leaves it on the account merged
// away. A query that asks "is this theirs?" of such a column says
// `<column> IN ` + this, and the person keeps what they sent.
inline constexpr std::string_view kSqlAccountsHeldByPerson =
    "(WITH RECURSIVE accounts(id) AS ("
    "SELECT $1::bigint "
    "UNION SELECT m.duplicate_person_id FROM person_merges m "
    "JOIN accounts a ON m.kept_person_id = a.id) "
    "SELECT id FROM accounts)";

}  // namespace TableHelpers
