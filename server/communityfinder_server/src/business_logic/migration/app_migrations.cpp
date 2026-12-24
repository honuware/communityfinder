#include "business_logic/migration/app_migrations.h"

#include <stdexcept>
#include <string>

#include "business_logic/app_database_config.h"
#include "business_logic/create_app_tables.h"
#include "business_logic/migration/migration_namespace.h"
#include "db_schema/event_sources.h"
#include "db_schema/events.h"
#include "db_schema/guide_pages.h"
#include "db_schema/listing_claims.h"
#include "db_schema/make_database_info.h"
#include "db_schema/permissions.h"
#include "db_schema/role_permissions.h"
#include "db_schema/roles.h"
#include "db_schema/series.h"

namespace Migration {

namespace {

// AD1: the guide_curator role, holding manage_guide, which the seed now makes
// (PopulateAppPermissions). A database seeded before it gets it here. Each step
// does nothing when its row is there already, so a re-run, or a database the
// seed already gave the role, is left as it is. A database without
// manage_guide (GD2's) can't be given a role that grants nothing: it throws,
// and the runner rolls the migration back and doesn't record it.
void AddGuideCuratorRole(Transaction& transaction) {
    const std::string roles(DbSchema::kRolesTable);
    const std::string rolesId(DbSchema::kRolesId);
    const std::string rolesName(DbSchema::kRolesName);
    const std::string permissions(DbSchema::kPermissionsTable);
    const std::string permissionsId(DbSchema::kPermissionsId);
    const std::string permissionsName(DbSchema::kPermissionsName);
    const std::string rolePermissions(DbSchema::kRolePermissionsTable);
    const std::string rolePermissionsRoleId(DbSchema::kRolePermissionsRoleId);
    const std::string rolePermissionsPermissionId(DbSchema::kRolePermissionsPermissionId);

    transaction.RunSqlStatement(
        "INSERT INTO " + roles + " (" + rolesName + ", "
            + std::string(DbSchema::kRolesDescription) + ")"
            + " SELECT $1::varchar, $2::varchar WHERE NOT EXISTS (SELECT 1 FROM "
            + roles + " WHERE " + rolesName + " = $1)",
        std::string(DbSchema::kRoleNameGuideCurator),
        std::string(DbSchema::kRoleGuideCuratorDescription));

    transaction.RunSqlStatement(
        "INSERT INTO " + rolePermissions + " (" + rolePermissionsRoleId + ", "
            + rolePermissionsPermissionId + ")"
            + " SELECT r." + rolesId + ", p." + permissionsId
            + " FROM " + roles + " r, " + permissions + " p"
            + " WHERE r." + rolesName + " = $1 AND p." + permissionsName + " = $2"
            + " AND NOT EXISTS (SELECT 1 FROM " + rolePermissions + " rp WHERE rp."
            + rolePermissionsRoleId + " = r." + rolesId + " AND rp."
            + rolePermissionsPermissionId + " = p." + permissionsId + ")",
        std::string(DbSchema::kRoleNameGuideCurator),
        std::string(DbSchema::kPermissionManageGuide));

    const std::string grants = transaction.RunSqlStatementReturningOneValue(
        "SELECT count(*) FROM " + rolePermissions + " rp JOIN " + roles + " r ON r."
            + rolesId + " = rp." + rolePermissionsRoleId + " JOIN " + permissions
            + " p ON p." + permissionsId + " = rp." + rolePermissionsPermissionId
            + " WHERE r." + rolesName + " = $1 AND p." + permissionsName + " = $2",
        std::string(DbSchema::kRoleNameGuideCurator),
        std::string(DbSchema::kPermissionManageGuide));
    if (grants != "1") {
        throw std::runtime_error(
            "0001_guide_curator_role: the database has no manage_guide permission to grant");
    }
}

// A FALSE-by-default flag, added only when it isn't there.
void AddFlagColumn(Transaction& transaction, std::string_view table, std::string_view column) {
    transaction.RunSqlStatement(
        "ALTER TABLE " + std::string(table) + " ADD COLUMN IF NOT EXISTS "
            + std::string(column) + " BOOLEAN NOT NULL DEFAULT false");
}

// EV7: the 18+ flags. Every existing row becomes false: it doesn't guess from
// the venue, so a curator marks what's already listed.
void AddAdultEvents(Transaction& transaction) {
    AddFlagColumn(transaction, DbSchema::kEventsTable, DbSchema::kEventsAdult);
    AddFlagColumn(transaction, DbSchema::kSeriesTable, DbSchema::kSeriesAdult);
    AddFlagColumn(transaction, DbSchema::kEventSourcesTable, DbSchema::kEventSourcesDefaultAdult);
    // Who turned on 18+ events: the table MakeAdultEventOptInsTable describes. No
    // one has said yes yet, so it starts empty.
    transaction.RunSqlStatement(
        "CREATE TABLE IF NOT EXISTS adult_event_opt_ins ("
        "id BIGSERIAL PRIMARY KEY, "
        "person_id BIGINT NOT NULL REFERENCES people (id) ON DELETE CASCADE, "
        "created_us BIGINT NOT NULL DEFAULT now_us(), "
        "UNIQUE (person_id))");
}

// PL5: listing_claims' unique indexes let a person have one pending and one
// approved claim on a listing, where they allowed only one of either, so that
// merging two accounts never drops an approved claim. A new database is made
// with the new indexes; there this drops nothing and makes nothing.
void SplitLiveClaimIndexesByStatus(Transaction& transaction) {
    for (const char* column :
         { "venue_id", "organization_id", "service_listing_id", "series_id" }) {
        transaction.RunSqlStatement(
            "DROP INDEX IF EXISTS listing_claims_live_" + std::string(column) + "_idx");
    }
    DbSchema::CreateListingClaimsIndexes(transaction);
}

// GD4: the dropdowns Manage Data offers for every fixed list, which the seed
// now makes. A database seeded before them gets them here. It only adds rows to
// admin_enums, admin_enum_values and admin_column_enums, and nothing at all when
// they are there. A column this database does not have yet is skipped: the
// migration that adds the column calls EnsureAdminEnums again.
void AddAdminEnums(Transaction& transaction, DatabaseHelper databaseHelper) {
    EnsureAdminEnums(
        transaction, databaseHelper, DbSchema::MakeDatabaseInfo(App::kDatabaseName),
        MissingColumnInfo::kSkip);
}

}  // namespace

std::vector<Migration> BuildAppMigrations(DatabaseHelper databaseHelper) {
    // App (CommunityFinder) changes that must reach an already-provisioned
    // database. Each id is built with NamespacedMigrationId(kAppMigrationNamespace,
    // "NNNN_name") so it stays in the app's id namespace.
    return {
        Migration{
            NamespacedMigrationId(kAppMigrationNamespace, "0001_guide_curator_role"),
            AddGuideCuratorRole,
        },
        Migration{
            NamespacedMigrationId(kAppMigrationNamespace, "0002_adult_events"),
            AddAdultEvents,
        },
        Migration{
            NamespacedMigrationId(kAppMigrationNamespace, "0003_admin_enums"),
            [databaseHelper](Transaction& transaction) {
                AddAdminEnums(transaction, databaseHelper);
            },
        },
        Migration{
            NamespacedMigrationId(kAppMigrationNamespace, "0004_claim_indexes_by_status"),
            SplitLiveClaimIndexesByStatus,
        },
    };
}

}  // namespace Migration
