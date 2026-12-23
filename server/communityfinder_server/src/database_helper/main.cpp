#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>

#include <absl/flags/flag.h>
#include <absl/flags/parse.h>
#include <pqxx/pqxx>

#include "business_logic/app_database_config.h"
#include "business_logic/migration/all_migrations.h"
#include "business_logic/migration/migrate_command.h"
#include "business_logic/populate_sample_data.h"
#include "business_logic/registry/registry_command.h"
#include "create_database.h"
#include "database_helper/helper_flags.h"
#include "database_helper/install_schema.h"
#include "db_schema/make_database_info.h"
#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_access/production_transaction_provider.h"
#include "sql_util/database_access/transaction_provider.h"
#include "util/clock.h"
#include "util/destructive_guard.h"
#include "util/logging.h"

ABSL_FLAG(bool, recreate_database, false,
    "Drop and recreate the entire database from scratch (destructive). "
    "Requires HONUWARE_ALLOW_DESTRUCTIVE=1 in the environment.");

ABSL_FLAG(bool, install_schema, false,
    "Install the full schema and seed into the existing, empty database this "
    "process connects to (HONUWARE_DB_NAME). Never drops or creates a database. "
    "Refuses a database that has any table, unless --force.");

ABSL_FLAG(bool, force, false,
    "With --install_schema: install over a database that has tables, dropping "
    "each one the schema defines. Destructive: requires "
    "HONUWARE_ALLOW_DESTRUCTIVE=1.");

ABSL_FLAG(bool, migrate, false,
    "Apply pending schema migrations to the existing database. Non-destructive. "
    "Suitable for production deploys. For a database that already has the "
    "schema: an empty one needs --install_schema first.");

ABSL_FLAG(bool, populate_sample_data, false,
    "Add made-up sample data for trying the site out: a small guide and four "
    "weeks of events from today. Safe to re-run (a later run moves the events "
    "along). Runs after --recreate_database when both are given. Requires "
    "HONUWARE_ALLOW_DESTRUCTIVE=1, so it can never reach production.");

// A folder that knows whether it was on the command line: "--load_registry=" is
// the copy beside this program, and no flag at all is not loading.
struct FolderFlag {
    bool given = false;
    std::string folder;
};

bool AbslParseFlag(absl::string_view text, FolderFlag* flag, std::string* /*error*/) {
    flag->given = true;
    flag->folder = std::string(text);
    return true;
}

std::string AbslUnparseFlag(const FolderFlag& flag) {
    return flag.folder;
}

ABSL_FLAG(FolderFlag, check_registry, FolderFlag{},
    "Check the guide's content files in this folder (empty: the data folder beside "
    "this program) and print every problem. Never connects to a database.");

ABSL_FLAG(FolderFlag, load_registry, FolderFlag{},
    "Check the guide's content files in this folder (empty: the data folder beside "
    "this program), then add the listings that aren't there yet, and the pages as "
    "drafts. Only adds. May follow one of the schema flags in the same run.");

namespace {

int RunRecreate() {
    try {
        EnsureDestructiveAllowed();
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    LogInfo() << "[database_helper] event=recreate_database_starting\n";
    try {
        CreateAndPopulateDatabases();
    } catch (const pqxx::sql_error& e) {
        std::cerr << "recreate_database SQL error: " << e.what()
                  << "\n  QUERY: " << e.query() << "\n";
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "recreate_database failed: " << e.what() << "\n";
        return 1;
    }
    LogInfo() << "[database_helper] event=recreate_database_done\n";
    return 0;
}

int RunInstallSchema(bool force) {
    LogInfo() << "[database_helper] event=install_schema_starting\n";
    int exitCode = 1;
    try {
        DatabaseHelper databaseHelper = MakeProductionDatabaseHelper(App::kDatabaseName);
        databaseHelper.RunInTransaction("InstallSchema", [&](Transaction& transaction) {
            exitCode = InstallSchema(
                transaction, databaseHelper, DbSchema::MakeDatabaseInfo(App::kDatabaseName), force,
                std::cerr);
            });
    } catch (const pqxx::sql_error& e) {
        std::cerr << "install_schema SQL error: " << e.what()
                  << "\n  QUERY: " << e.query() << "\n";
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "install_schema failed: " << e.what() << "\n";
        return 1;
    }
    LogInfo() << "[database_helper] event=install_schema_done exit_code=" << exitCode << "\n";
    return exitCode;
}

int RunMigrate() {
    LogInfo() << "[database_helper] event=migrate_starting\n";
    DatabaseHelper databaseHelper = MakeProductionDatabaseHelper(App::kDatabaseName);
    auto transactionProvider = MakeProductionTransactionProvider(databaseHelper);
    int rc = Migration::RunMigrateCommand(
        *transactionProvider,
        databaseHelper,
        Migration::BuildAllMigrations(databaseHelper));
    LogInfo() << "[database_helper] event=migrate_done exit_code=" << rc << "\n";
    return rc;
}

int RunPopulateSampleData() {
    try {
        EnsureDestructiveAllowed();
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    LogInfo() << "[database_helper] event=populate_sample_data_starting\n";
    SampleDataReport report;
    try {
        DatabaseHelper databaseHelper = MakeProductionDatabaseHelper(App::kDatabaseName);
        databaseHelper.RunInTransaction("PopulateSampleData", [&](Transaction& transaction) {
            report = PopulateSampleData(
                transaction, databaseHelper, FirstAdministratorPersonId(transaction));
            });
    } catch (const pqxx::sql_error& e) {
        std::cerr << "populate_sample_data SQL error: " << e.what()
                  << "\n  QUERY: " << e.query() << "\n";
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "populate_sample_data failed: " << e.what() << "\n";
        return 1;
    }

    PrintSampleDataReport(report, std::cout);
    LogInfo() << "[database_helper] event=populate_sample_data_done\n";
    return 0;
}

int RunLoadRegistry(const Registry::RegistryFiles& files) {
    LogInfo() << "[database_helper] event=load_registry_starting\n";
    int exitCode = 1;
    try {
        DatabaseHelper databaseHelper = MakeProductionDatabaseHelper(App::kDatabaseName);
        databaseHelper.RunInTransaction("LoadRegistry", [&](Transaction& transaction) {
            exitCode = Registry::LoadRegistryCommand(
                transaction, databaseHelper, files, std::cout);
            });
    } catch (const std::exception& e) {
        std::cerr << "Registry not loaded, nothing was changed.\n" << e.what() << "\n";
        return 1;
    }
    LogInfo() << "[database_helper] event=load_registry_done exit_code=" << exitCode << "\n";
    return exitCode;
}

}  // namespace

int main(int argc, char** argv)
{
    InitializeLogging();
    absl::ParseCommandLine(argc, argv);

    HelperFlags flags;
    flags.recreateDatabase = absl::GetFlag(FLAGS_recreate_database);
    flags.installSchema = absl::GetFlag(FLAGS_install_schema);
    flags.migrate = absl::GetFlag(FLAGS_migrate);
    flags.populateSampleData = absl::GetFlag(FLAGS_populate_sample_data);
    flags.force = absl::GetFlag(FLAGS_force);
    const FolderFlag checkFolder = absl::GetFlag(FLAGS_check_registry);
    const FolderFlag loadFolder = absl::GetFlag(FLAGS_load_registry);
    flags.checkRegistry = checkFolder.given;
    flags.loadRegistry = loadFolder.given;
    if (const std::string error = HelperFlagsError(flags); !error.empty()) {
        std::cerr << error;
        return 1;
    }
    // HONUWARE_TEST_CLOCK (6b.2): a walkthrough's scratch database is seeded
    // on the same clock its server will run on. Read before the first
    // connection, which carries the offset.
    try {
        Util::StartClockFromEnvironment();
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }

    if (flags.checkRegistry) {
        return Registry::CheckRegistryCommand(checkFolder.folder, std::cout);
    }
    // Before anything touches a database: a bad file stops the whole run.
    std::optional<Registry::RegistryFiles> registryFiles;
    if (flags.loadRegistry) {
        registryFiles = Registry::ReadGoodFiles(loadFolder.folder, std::cout);
        if (!registryFiles) return 1;
    }

    int rc = 0;
    if (flags.recreateDatabase) {
        rc = RunRecreate();
    } else if (flags.installSchema) {
        rc = RunInstallSchema(flags.force);
    } else if (flags.migrate) {
        rc = RunMigrate();
    }
    if (rc == 0 && flags.populateSampleData) {
        rc = RunPopulateSampleData();
    }
    if (rc == 0 && registryFiles) {
        rc = RunLoadRegistry(*registryFiles);
    }
    return rc;
}
