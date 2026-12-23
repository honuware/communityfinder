#include "business_logic/migration/app_migrations.h"

#include <stdexcept>
#include <string>

#include "business_logic/app_database_config.h"
#include "business_logic/create_app_tables.h"
#include "business_logic/migration/migration_namespace.h"
#include "db_schema/guide_pages.h"
#include "db_schema/make_database_info.h"
#include "db_schema/permissions.h"
#include "db_schema/role_permissions.h"
#include "db_schema/roles.h"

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
            NamespacedMigrationId(kAppMigrationNamespace, "0003_admin_enums"),
            [databaseHelper](Transaction& transaction) {
                AddAdminEnums(transaction, databaseHelper);
            },
        },
    };
}

}  // namespace Migration
