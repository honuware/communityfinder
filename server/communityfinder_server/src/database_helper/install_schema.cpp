#include "database_helper/install_schema.h"

#include "database_helper/create_database.h"
#include "util/destructive_guard.h"

bool HasPublicTables(Transaction& transaction) {
    // Not DbMeta::ListTables: it leaves out only pg_catalog, so it lists the
    // information_schema tables every database has, a brand-new one included,
    // and a check built on it would refuse every database.
    return transaction.RunSqlStatementReturningOneValue(
        "SELECT count(*) FROM pg_tables WHERE schemaname = 'public'") != "0";
}

int InstallSchema(
    Transaction& transaction, DatabaseHelper databaseHelper,
    DbSchema::DatabaseInfo databaseInfo, bool force, std::ostream& error) {
    if (force && !IsDestructiveAllowed()) {
        error << "--install_schema --force refused: it drops the tables already in the database, "
                 "so it needs " << kDestructiveAllowedEnvVar << "=1 in the environment.\n";
        return 1;
    }
    if (!force && HasPublicTables(transaction)) {
        error << "--install_schema refused: the database already has tables.\n"
                 "It installs a schema into an EMPTY database.\n"
                 "  - To apply schema changes to a database already in use, use --migrate.\n"
                 "  - To drop its tables and install anyway, add --force (requires "
              << kDestructiveAllowedEnvVar << "=1).\n";
        return 1;
    }
    CreateSchemaAndPopulate(transaction, databaseHelper, databaseInfo);
    return 0;
}
