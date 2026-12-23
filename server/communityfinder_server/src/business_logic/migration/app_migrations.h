#pragma once

#include <vector>

#include "business_logic/migration/migration_runner.h"

namespace Migration {

// The **app** migration stream (CommunityFinder). This builder is app-side (it
// evolves app tables — the events domain and whatever follows). Every migration
// it returns is recorded under the `kAppMigrationNamespace` id namespace (see
// NamespacedMigrationId), so it can never collide with a honuware framework
// migration. It is applied *after* the framework stream — see BuildAllMigrations.
//
// The fresh-install app schema and seed are built by MakeDatabaseInfo +
// CreateTables and PopulateAppTables; a migration is added here only for a
// change an already-provisioned database must also get (AD1's guide_curator
// role is the first). Make each one safe to run on a database that already has
// the change, since a fresh seed has it before --migrate first runs. When you
// add one:
//   1. Pick the next app local id ("0001_...", "0002_...").
//   2. Append `{ NamespacedMigrationId(kAppMigrationNamespace, "0001_..."), apply }`.
// `databaseHelper` is the one the migrations run on: a migration that uses the
// table helpers hands it to them.
std::vector<Migration> BuildAppMigrations(DatabaseHelper databaseHelper);

}  // namespace Migration
