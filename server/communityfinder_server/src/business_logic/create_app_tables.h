#pragma once

#include <string_view>
#include <vector>

#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_access/transaction.h"
#include "sql_util/schema/database_info.h"

// The app halves of create_database, mirroring honuware's
// business_logic/create_framework_tables.h: create_database.cpp composes these
// after the framework halves.
//
// They live in communityfinder_core, not the database_helper executable, so a
// test can run them. The test harness builds its schema from MakeDatabaseInfo
// and never runs the seed, so without this nothing in the gate would execute the
// app's DDL list or its seed rows until a live --recreate_database.

// Creates the app tables (AppTableCreationOrder) and their indexes. Runs after
// CreateFrameworkTables: app tables may reference framework tables as FK
// parents, never the reverse.
void CreateAppTables(
    Transaction& transaction, DbSchema::DatabaseInfo databaseInfo);

// The tables CreateAppTables builds, in FK / creation order.
//
// Exposed so a test can compare it against MakeAppTables. honuware learned this
// on `site_assets`, which was registered in its schema but missing from the
// creation list, so no database ever had the table.
const std::vector<std::string_view>& AppTableCreationOrder();

// What EnsureAdminEnums does about a fixed-list column with no
// admin_column_data_info row. The seed refuses it: someone added a column and
// forgot its row. A migration skips it: a database that is behind doesn't have a
// column a later migration adds, and must still be able to get that far.
enum class MissingColumnInfo { kRefuse, kSkip };

// Gives Manage Data a dropdown for every not-null column that takes a fixed list
// of values (DbSchema::FixedLists, which reads them from the check constraints, so
// a dropdown can't offer a value the database refuses): an admin_enums row named
// `{table}.{column}`, its values in the check's order, and its link to the
// column. Safe to run again: an enum that's there keeps its rows, and gains any
// value its check has gained, at the end.
void EnsureAdminEnums(
    Transaction& transaction, DatabaseHelper databaseHelper,
    DbSchema::DatabaseInfo databaseInfo,
    MissingColumnInfo missingColumnInfo = MissingColumnInfo::kRefuse);

// Seeds the app's own rows into the just-created tables:
//   - the shared vocabularies (categories, scene tags, neighborhoods), copied
//     verbatim from GD1 §1–§3,
//   - the admin CRUD editor's metadata for every app table: top-level
//     registration, column data-info + friendly names, table friendly names,
//     display templates, and the nested (child) tables,
//   - a dropdown for every fixed list (EnsureAdminEnums),
//   - the app permissions, each granted to the framework Administrator role:
//     `manage_events`, mapped to every events-domain table, and
//     `manage_guide`, mapped to every guide table plus venues
//     (`run_scheduled_jobs`, which gates the job endpoints, is honuware's),
//   - photo support for venues, events, organizations, places, and guide pages,
//   - the public `allowed_tables` entries — the vocabularies and venues are
//     read anonymously through the framework's generic table reads (EV1 OQ1).
//     No guide table is public this way (GD2 OQ4).
// Runs after PopulateFrameworkTables, which seeds the Administrator role the
// grant looks up by name — so a test must run both, in that order.
void PopulateAppTables(
    Transaction& transaction, DatabaseHelper databaseHelper,
    DbSchema::DatabaseInfo databaseInfo);

// EV4 §2.2: the scheduler service account (App::kSchedulerServiceAccountEmail),
// whose `scheduler` role holds only `run_scheduled_jobs`. The caller passes
// SCHEDULER_SERVICE_ACCOUNT_PASSWORD's value; an empty one skips the account,
// writing nothing, and returns false so the caller can say so (EV4 OQ2: a
// developer who never runs communityfinder_helper needn't set it). Idempotent:
// an existing account is left alone. Runs after PopulateFrameworkTables, which
// seeds the permission it links.
bool ProvisionSchedulerAccount(
    Transaction& transaction, DatabaseHelper databaseHelper,
    std::string_view password);

// CM3 OQ10: overwrites honuware's config_secrets rows with
// App::FillInFrameworkSecretOverrides' values (the public photo cap, 1600×1200).
// Runs after PopulateFrameworkTables, which seeds those rows. Throws if one is
// missing, so a key honuware renames or stops seeding fails the seed rather
// than leaving the site quietly on honuware's value.
void ApplyFrameworkSecretOverrides(Transaction& transaction);
