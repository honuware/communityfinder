#include "database_helper/install_schema.h"

#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include "business_logic/app_database_config.h"
#include "business_logic/destructive_env_test_support.h"
#include "business_logic/migration/all_migrations.h"
#include "business_logic/migration/migrate_command.h"
#include "business_logic/populate_sample_data.h"
#include "db_schema/make_database_info.h"
#include "test/src/util/database_test_helper.h"
#include "test/src/util/test_transaction_provider.h"

// --install_schema, run on the test database inside a transaction that is
// rolled back. The harness fills that database with every table, so it stands
// for one in use; MakeDatabaseEmpty stands for a new one.
namespace {

void MakeDatabaseEmpty(Transaction& transaction) {
    transaction.RunSqlStatement("DROP SCHEMA public CASCADE");
    transaction.RunSqlStatement("CREATE SCHEMA public");
}

std::string Count(Transaction& transaction, const std::string& table) {
    return transaction.RunSqlStatementReturningOneValue("SELECT count(*) FROM " + table);
}

TEST(InstallSchemaTest, HasPublicTablesSeesAnyTableAndNothingElse) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("HasPublicTables", [&](Transaction& transaction) {
        EXPECT_TRUE(HasPublicTables(transaction));

        // A new database still has pg_catalog's and information_schema's tables.
        MakeDatabaseEmpty(transaction);
        EXPECT_FALSE(HasPublicTables(transaction));

        // Someone else's table counts as much as one of ours.
        transaction.RunSqlStatement("CREATE TABLE somebody_elses (id BIGINT)");
        EXPECT_TRUE(HasPublicTables(transaction));
    });
}

TEST(InstallSchemaTest, InstallsIntoAnEmptyDatabaseThenEveryMigrationRuns) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("InstallThenMigrate", [&](Transaction& transaction) {
        ScopedDestructiveEnv notAllowed(nullptr);
        MakeDatabaseEmpty(transaction);
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        std::ostringstream error;

        ASSERT_EQ(InstallSchema(transaction, databaseHelper,
                                DbSchema::MakeDatabaseInfo(App::kDatabaseName), /*force=*/false, error),
                  0);
        EXPECT_EQ(error.str(), "");
        // The schema, the vocabularies and the accounts: a site someone can run.
        EXPECT_EQ(Count(transaction, "events"), "0");
        EXPECT_NE(Count(transaction, "neighborhoods"), "0");
        EXPECT_EQ(FirstAdministratorPersonId(transaction), 1);

        // --migrate straight after it, and again: a seeded database has every
        // change already and an empty schema_migrations, so each one runs.
        auto transactionProvider = MakeTestTransactionProvider(transaction);
        const auto migrations = Migration::BuildAllMigrations(databaseHelper);
        EXPECT_EQ(Migration::RunMigrateCommand(*transactionProvider, databaseHelper, migrations), 0);
        EXPECT_EQ(Count(transaction, "schema_migrations"), std::to_string(migrations.size()));
        EXPECT_EQ(Migration::RunMigrateCommand(*transactionProvider, databaseHelper, migrations), 0);
    });
}

TEST(InstallSchemaTest, RefusesADatabaseWithTablesAndLeavesThemAlone) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("InstallRefused", [&](Transaction& transaction) {
        // Being allowed isn't being asked: without --force it still refuses.
        ScopedDestructiveEnv allowed("1");
        testDb.AddPerson(transaction, "kept@example.com", "Kept", "Person", "hash");
        std::ostringstream error;

        EXPECT_EQ(InstallSchema(transaction, testDb.GetDatabaseHelper(),
                                DbSchema::MakeDatabaseInfo(App::kDatabaseName), /*force=*/false, error),
                  1);
        EXPECT_NE(error.str().find("already has tables"), std::string::npos);
        EXPECT_NE(error.str().find("--migrate"), std::string::npos);
        EXPECT_EQ(Count(transaction, "people WHERE email = 'kept@example.com'"), "1");
    });
}

TEST(InstallSchemaTest, ForceIsRefusedWithoutTheEnvironmentVariable) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ForceRefused", [&](Transaction& transaction) {
        testDb.AddPerson(transaction, "kept@example.com", "Kept", "Person", "hash");
        // Only exactly "1" allows it.
        for (const char* value : { static_cast<const char*>(nullptr), "0", "true" }) {
            ScopedDestructiveEnv notAllowed(value);
            std::ostringstream error;
            EXPECT_EQ(InstallSchema(transaction, testDb.GetDatabaseHelper(),
                                    DbSchema::MakeDatabaseInfo(App::kDatabaseName), /*force=*/true,
                                    error),
                      1);
            EXPECT_NE(error.str().find("HONUWARE_ALLOW_DESTRUCTIVE=1"), std::string::npos);
        }
        EXPECT_EQ(Count(transaction, "people WHERE email = 'kept@example.com'"), "1");
    });
}

TEST(InstallSchemaTest, ForceWithTheEnvironmentVariableInstallsOverTheTables) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ForceInstalls", [&](Transaction& transaction) {
        ScopedDestructiveEnv allowed("1");
        testDb.AddPerson(transaction, "gone@example.com", "Gone", "Person", "hash");
        std::ostringstream error;

        EXPECT_EQ(InstallSchema(transaction, testDb.GetDatabaseHelper(),
                                DbSchema::MakeDatabaseInfo(App::kDatabaseName), /*force=*/true, error),
                  0);
        EXPECT_EQ(error.str(), "");
        EXPECT_EQ(Count(transaction, "people WHERE email = 'gone@example.com'"), "0");
        EXPECT_NE(FirstAdministratorPersonId(transaction), 0);
    });
}

}  // namespace
