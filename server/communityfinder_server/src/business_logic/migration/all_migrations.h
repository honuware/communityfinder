#pragma once

#include <vector>

#include "business_logic/migration/migration_runner.h"

namespace Migration {

// Returns the canonical list of all migrations the application knows about,
// in the order they should be applied. Each migration carries a unique,
// *namespaced* id ("honuware/0002_…" or "app/0002_…", see
// migration_namespace.h) and an `apply` callback that performs the schema
// change inside a transaction.
//
// This is the app-side **composition root**: it concatenates the honuware
// framework stream (BuildFrameworkMigrations, from honuware_platform) followed
// by the app stream (BuildAppMigrations, app-side). Because the two streams live
// in disjoint id namespaces, honuware upgrades and app schema changes can be
// evolved independently and applied to every tenant DB in a loop without
// colliding.
//
// The fresh-install schema is established by the database helper's
// `--recreate_database` or `--install_schema`. Migrations evolve a database
// that already exists: `--migrate` applies whichever of them it hasn't
// recorded yet, so each must be safe to run straight after either.
//
// When you add a migration, add it to the correct stream (framework_migrations
// or app_migrations), NOT here:
//   1. Pick the next local id in that stream ("0002_xxx", "0003_xxx", …).
//   2. Append `{ NamespacedMigrationId(<namespace>, "000N_xxx"), apply }`.
//   3. Add a test in that stream's test coverage verifying the new id.
std::vector<Migration> BuildAllMigrations(DatabaseHelper databaseHelper);

}  // namespace Migration
