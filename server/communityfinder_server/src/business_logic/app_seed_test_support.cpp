#include "business_logic/app_seed_test_support.h"

#include "business_logic/create_app_tables.h"
#include "business_logic/create_framework_tables.h"
#include "db_schema/roles.h"
#include "sql_util/table_helpers/role_assignments.h"
#include "sql_util/table_helpers/roles.h"

namespace AppSeedTest {

void SeedAsRecreateDatabaseDoes(Transaction& transaction, TestDatabaseUtil& testDb) {
    PopulateFrameworkTables(transaction, testDb.GetDatabaseHelper(), testDb.GetDatabaseInfo());
    PopulateAppTables(transaction, testDb.GetDatabaseHelper(), testDb.GetDatabaseInfo());
}

std::vector<std::string> PermissionsOfRole(Transaction& transaction, std::string_view roleName) {
    std::vector<std::string> names;
    for (const auto& row : transaction.RunSqlStatementReturningStringTable(
             "SELECT p.name FROM role_permissions rp "
             "JOIN roles r ON r.id = rp.role_id "
             "JOIN permissions p ON p.id = rp.permission_id "
             "WHERE r.name = $1 ORDER BY p.name",
             std::string(roleName))) {
        names.push_back(row.at(0));
    }
    return names;
}

std::string RoleDescription(Transaction& transaction, std::string_view roleName) {
    const auto rows = transaction.RunSqlStatementReturningStringTable(
        "SELECT description FROM roles WHERE name = $1", std::string(roleName));
    return rows.empty() ? std::string() : rows.at(0).at(0);
}

void AssignSeededRole(Transaction& transaction, TestDatabaseUtil& testDb, int64_t personId,
                      std::string_view roleName) {
    const int64_t roleId = std::stoll(
        TableHelpers::Roles(testDb.GetDatabaseHelper())
            .GetRole(transaction, roleName)
            .at(std::string(DbSchema::kRolesId)));
    TableHelpers::RoleAssignments(testDb.GetDatabaseHelper())
        .AddRoleAssignment(transaction, personId, roleId);
}

}  // namespace AppSeedTest
