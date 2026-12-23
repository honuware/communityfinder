#pragma once

#include <ostream>

#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_access/transaction.h"
#include "sql_util/schema/database_info.h"

// Whether the database has any table in the `public` schema, ours or not.
bool HasPublicTables(Transaction& transaction);

// `--install_schema`: installs the full schema and seed into the database the
// transaction is on, which must exist already. Unlike --recreate_database it
// never drops or creates a database, so it needs no CREATEDB privilege and goes
// wherever HONUWARE_DB_NAME points: a slot's scratch database, or a managed one.
//
// Creating the schema drops each table it defines, so a database with any table
// is refused unless `force` is set, and `force` is refused, whatever the database
// holds, unless HONUWARE_ALLOW_DESTRUCTIVE=1. The check and the install share the
// one transaction, so a failure leaves the database as it was.
//
// Returns the exit code: 0, or 1 with the reason on `error` and nothing changed.
// A failure of the install itself throws.
int InstallSchema(
    Transaction& transaction, DatabaseHelper databaseHelper,
    DbSchema::DatabaseInfo databaseInfo, bool force, std::ostream& error);
