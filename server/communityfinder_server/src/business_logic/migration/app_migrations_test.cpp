#include "business_logic/migration/app_migrations.h"

#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/app_seed_test_support.h"
#include "business_logic/migration/migration_namespace.h"
#include "db_schema/guide_pages.h"
#include "sql_util/table_helpers/adult_event_opt_ins.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "test/src/util/database_test_helper.h"

namespace Migration {
namespace {

using AppSeedTest::PermissionsOfRole;
using AppSeedTest::RoleDescription;
using AppSeedTest::SeedAsRecreateDatabaseDoes;

// A database seeded before AD1: no guide_curator role.
void RemoveGuideCuratorRole(Transaction& transaction) {
    transaction.RunSqlStatement(
        "DELETE FROM role_permissions WHERE role_id IN "
        "(SELECT id FROM roles WHERE name = $1)",
        std::string(DbSchema::kRoleNameGuideCurator));
    transaction.RunSqlStatement("DELETE FROM roles WHERE name = $1",
                                std::string(DbSchema::kRoleNameGuideCurator));
}

std::string RoleCount(Transaction& transaction, std::string_view roleName) {
    return transaction.RunSqlStatementReturningOneValue(
        "SELECT count(*) FROM roles WHERE name = $1", std::string(roleName));
}

// The app migration with this local id ("0001_..."), applied once. Held in a
// named local: BuildAppMigrations() returns by value (see honuware's
// FrameworkMigrationsTest on the dangling pointer that cost).
void ApplyAppMigration(Transaction& transaction, std::string_view localId) {
    const std::vector<Migration> migrations = BuildAppMigrations();
    const std::string id = NamespacedMigrationId(kAppMigrationNamespace, localId);
    for (const Migration& migration : migrations) {
        if (migration.id == id) {
            migration.apply(transaction);
            return;
        }
    }
    FAIL() << id << " is missing from BuildAppMigrations";
}

// The app's ids share schema_migrations with honuware's, so each must carry the
// app namespace, and none may repeat.
TEST(AppMigrationsTest, EveryIdIsNamespacedAndUnique) {
    std::set<std::string> ids;
    const std::vector<Migration> migrations = BuildAppMigrations();
    for (const Migration& migration : migrations) {
        EXPECT_EQ(migration.id.rfind(std::string(kAppMigrationNamespace)
                                         + kMigrationNamespaceSeparator, 0),
                  0u)
            << migration.id << " is not in the app namespace";
        EXPECT_TRUE(ids.insert(migration.id).second) << migration.id << " appears twice";
        EXPECT_TRUE(static_cast<bool>(migration.apply)) << migration.id;
    }
}

// AD1: a database seeded before the guide_curator role gets it, holding only
// manage_guide, exactly as a new seed makes it.
TEST(AppMigrationsTest, GuideCuratorRoleMigrationAddsTheRole) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("GuideCuratorMigrationAdds", [&](Transaction& transaction) {
        SeedAsRecreateDatabaseDoes(transaction, testDb);
        RemoveGuideCuratorRole(transaction);
        ASSERT_EQ(RoleCount(transaction, DbSchema::kRoleNameGuideCurator), "0");

        ApplyAppMigration(transaction, "0001_guide_curator_role");

        EXPECT_EQ(RoleCount(transaction, DbSchema::kRoleNameGuideCurator), "1");
        EXPECT_EQ(RoleDescription(transaction, DbSchema::kRoleNameGuideCurator),
                  DbSchema::kRoleGuideCuratorDescription);
        EXPECT_EQ(PermissionsOfRole(transaction, DbSchema::kRoleNameGuideCurator),
                  std::vector<std::string>{ std::string(DbSchema::kPermissionManageGuide) });
    });
}

// A database without manage_guide can't be given a role that grants nothing:
// the migration throws (the runner then rolls it back and doesn't record it).
TEST(AppMigrationsTest, GuideCuratorRoleMigrationRefusesADatabaseWithoutManageGuide) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("GuideCuratorMigrationNoPermission", [&](Transaction& transaction) {
        SeedAsRecreateDatabaseDoes(transaction, testDb);
        RemoveGuideCuratorRole(transaction);
        transaction.RunSqlStatement("DELETE FROM permissions WHERE name = $1",
                                    std::string(DbSchema::kPermissionManageGuide));

        EXPECT_THROW(ApplyAppMigration(transaction, "0001_guide_curator_role"),
                     std::runtime_error);
    });
}

// Run on a database that already has the role (a new seed), or run twice, it
// changes nothing: one role, one grant.
TEST(AppMigrationsTest, GuideCuratorRoleMigrationLeavesAnExistingRoleAlone) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("GuideCuratorMigrationIdempotent", [&](Transaction& transaction) {
        SeedAsRecreateDatabaseDoes(transaction, testDb);
        const std::string roleId = transaction.RunSqlStatementReturningOneValue(
            "SELECT id FROM roles WHERE name = $1",
            std::string(DbSchema::kRoleNameGuideCurator));

        ApplyAppMigration(transaction, "0001_guide_curator_role");
        ApplyAppMigration(transaction, "0001_guide_curator_role");

        EXPECT_EQ(RoleCount(transaction, DbSchema::kRoleNameGuideCurator), "1");
        EXPECT_EQ(transaction.RunSqlStatementReturningOneValue(
                      "SELECT id FROM roles WHERE name = $1",
                      std::string(DbSchema::kRoleNameGuideCurator)),
                  roleId);
        EXPECT_EQ(PermissionsOfRole(transaction, DbSchema::kRoleNameGuideCurator),
                  std::vector<std::string>{ std::string(DbSchema::kPermissionManageGuide) });
    });
}

// The claims' unique indexes on this database, by name.
std::vector<std::string> ClaimUniqueIndexes(Transaction& transaction) {
    std::vector<std::string> names;
    for (const KeyValueTable& row : transaction.RunSqlStatementReturningKeyValueTableArray(
             "SELECT indexname FROM pg_indexes WHERE schemaname = current_schema() "
             "AND tablename = 'listing_claims' AND indexdef LIKE 'CREATE UNIQUE%' "
             "AND indexname <> 'listing_claims_pkey' ORDER BY indexname")) {
        names.push_back(row.at("indexname"));
    }
    return names;
}

// PL5: a database made with the old indexes, which refuse a pending claim
// beside an approved one, gets the ones a new database has. Run again, it
// changes nothing.
TEST(AppMigrationsTest, ClaimIndexMigrationReplacesTheOldIndexes) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ClaimIndexMigration", [&](Transaction& transaction) {
        for (const std::string column :
             { "venue_id", "organization_id", "service_listing_id", "series_id" }) {
            transaction.RunSqlStatement(
                "CREATE UNIQUE INDEX listing_claims_live_" + column + "_idx ON listing_claims ("
                + column + ", person_id) WHERE " + column
                + " IS NOT NULL AND status IN ('pending', 'approved')");
        }
        const std::vector<std::string> expected = {
            "listing_claims_one_each_organization_id_idx",
            "listing_claims_one_each_series_id_idx",
            "listing_claims_one_each_service_listing_id_idx",
            "listing_claims_one_each_venue_id_idx",
        };

        ApplyAppMigration(transaction, "0004_claim_indexes_by_status");
        EXPECT_EQ(ClaimUniqueIndexes(transaction), expected);

        ApplyAppMigration(transaction, "0004_claim_indexes_by_status");
        EXPECT_EQ(ClaimUniqueIndexes(transaction), expected);
    });
}

// EV7: a database made before the 18+ columns gets them, every row false, even
// at an 18+ venue. A second run changes nothing a curator has set since.
TEST(AppMigrationsTest, AdultEventsMigrationAddsTheFlagsAndIsIdempotent) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AdultEventsMigration", [&](Transaction& transaction) {
        transaction.RunSqlStatement("ALTER TABLE events DROP COLUMN adult");
        transaction.RunSqlStatement("ALTER TABLE series DROP COLUMN adult");
        transaction.RunSqlStatement("ALTER TABLE event_sources DROP COLUMN default_adult");
        transaction.RunSqlStatement("INSERT INTO venues (name) VALUES ('Iron & Oak')");
        transaction.RunSqlStatement(
            "INSERT INTO venue_profiles (venue_id, slug, adult) "
            "SELECT id, 'iron-and-oak', true FROM venues WHERE name = 'Iron & Oak'");
        transaction.RunSqlStatement(
            "INSERT INTO events (title, starts_at_us, venue_id) "
            "SELECT 'Leather Night', 1800000000000000, id FROM venues WHERE name = 'Iron & Oak'");
        transaction.RunSqlStatement("INSERT INTO series (title, slug) VALUES ('T4T', 't4t')");
        transaction.RunSqlStatement(
            "INSERT INTO event_sources (name, kind) VALUES ('A feed', 'ics_feed')");

        ApplyAppMigration(transaction, "0002_adult_events");
        auto value = [&](const std::string& sql) {
            return transaction.RunSqlStatementReturningOneValue(sql);
        };
        EXPECT_EQ(value("SELECT adult FROM events WHERE title = 'Leather Night'"), "f");
        EXPECT_EQ(value("SELECT adult FROM series WHERE slug = 't4t'"), "f");
        EXPECT_EQ(value("SELECT default_adult FROM event_sources WHERE name = 'A feed'"), "f");

        transaction.RunSqlStatement("UPDATE events SET adult = true");
        ApplyAppMigration(transaction, "0002_adult_events");
        EXPECT_EQ(value("SELECT adult FROM events WHERE title = 'Leather Night'"), "t");
        EXPECT_EQ(value("SELECT count(*) FROM information_schema.columns "
                        "WHERE table_name IN ('events', 'series', 'event_sources') "
                        "AND column_name IN ('adult', 'default_adult') "
                        "AND is_nullable = 'NO' AND column_default = 'false'"),
                  "3");
    });
}

// The table the migration makes is the one a new database gets, and running it
// again keeps the rows.
TEST(AppMigrationsTest, AdultEventsMigrationMakesTheOptInsTable) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AdultEventOptInsMigration", [&](Transaction& transaction) {
        auto shape = [&] {
            return transaction.RunSqlStatementReturningOneValue(
                       "SELECT string_agg(column_name || ' ' || data_type || ' ' || is_nullable || "
                       "' ' || coalesce(column_default, ''), '; ' ORDER BY ordinal_position) "
                       "FROM information_schema.columns WHERE table_name = 'adult_event_opt_ins'")
                + " | "
                + transaction.RunSqlStatementReturningOneValue(
                    "SELECT string_agg(definition, '; ' ORDER BY definition) FROM "
                    "(SELECT pg_get_constraintdef(oid) AS definition FROM pg_constraint "
                    "WHERE conrelid = 'adult_event_opt_ins'::regclass) AS constraints");
        };
        const std::string made = shape();
        transaction.RunSqlStatement("DROP TABLE adult_event_opt_ins");
        ApplyAppMigration(transaction, "0002_adult_events");
        EXPECT_EQ(shape(), made);

        const int64_t ada =
            ListingTest::AddPerson(transaction, testDb.GetDatabaseHelper(), "ada@example.com");
        TableHelpers::AdultEventOptIns(testDb.GetDatabaseHelper()).Add(transaction, ada);
        ApplyAppMigration(transaction, "0002_adult_events");
        EXPECT_EQ(transaction.RunSqlStatementReturningOneValue(
                      "SELECT count(*) FROM adult_event_opt_ins"),
                  "1");
    });
}

}  // namespace
}  // namespace Migration
