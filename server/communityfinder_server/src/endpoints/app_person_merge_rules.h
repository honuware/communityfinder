#pragma once

#include "endpoints/merge_people.h"

namespace Endpoints {

// How the app's own tables are merged when an admin merges a duplicate account
// into the one being kept (honuware's POST /api/manage/merge_people), which
// RegisterAppServices registers on the WebApp. The framework finds every table
// with a foreign key to a person and moves its rows to the kept account, so a
// table with nothing special about it needs no entry here. These do:
//   - listing_claims: its "one live claim per person per listing" indexes have a
//     condition, which the merge won't judge by itself, so without a rule it
//     refuses every merge. The claims move. Where both accounts have a live
//     claim on one listing, the kept account's stays, whatever its status: if
//     only the duplicate's was approved, a curator approves the other again.
//   - Accounts at the service-account domain (the scheduler's) are refused on
//     either side of a merge, and so is the admin's own signed-in account as the
//     duplicate.
//
// A person column that is a plain id, not a foreign key, isn't seen by the
// merge at all. app_person_merge_rules_test.cpp lists every person column the
// app has, with why each is right, and fails on one that isn't listed.
PersonMergeRulesService MakeAppPersonMergeRules();

}  // namespace Endpoints
