#include "business_logic/feedback/feedback_test_support.h"

#include <stdexcept>

#include "business_logic/auth/person.h"
#include "db_schema/admin_alerts.h"
#include "db_schema/listing_claims.h"
#include "db_schema/people.h"
#include "db_schema/permissions.h"
#include "sql_util/table_helpers/admin_alerts.h"
#include "sql_util/table_helpers/listing_claims.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "sql_util/table_helpers/people.h"
#include "sql_util/table_helpers/permissions.h"
#include "sql_util/table_helpers/role_assignments.h"
#include "sql_util/table_helpers/role_permissions.h"
#include "sql_util/table_helpers/roles.h"
#include "util/secrets/secret_keys.h"
#include "util/secrets/secrets_helper.h"
#include "util/types.h"

namespace FeedbackTest {

int64_t AddConfirmedPerson(
    Transaction& transaction, DatabaseHelper databaseHelper, std::string_view email,
    std::string_view firstName, std::string_view lastName) {
    Auth::PersonHelper(databaseHelper).CreateFullyValidatedUser(
        transaction, { std::string(email), std::string(firstName), std::string(lastName) },
        "Password123!");
    return std::stoll(TableHelpers::People(databaseHelper)
                          .LookupPersonByEmail(transaction, email)
                          .at(std::string(DbSchema::kPeopleId)));
}

int64_t AddRoleWith(
    Transaction& transaction, DatabaseHelper databaseHelper, std::string_view roleName,
    std::string_view permissionName) {
    TableHelpers::Permissions permissions(databaseHelper);
    int64_t permissionId = 0;
    try {
        permissionId = std::stoll(permissions.GetPermission(transaction, permissionName)
                                      .at(std::string(DbSchema::kPermissionsId)));
    }
    catch (const std::exception&) {
        permissionId = permissions.AddPermission(transaction, permissionName, "test");
    }
    const int64_t roleId = TableHelpers::Roles(databaseHelper).AddRole(transaction, roleName, "test");
    TableHelpers::RolePermissions(databaseHelper).AddRolePermission(transaction, roleId, permissionId);
    return roleId;
}

void AddToRole(Transaction& transaction, DatabaseHelper databaseHelper, int64_t personId, int64_t roleId) {
    TableHelpers::RoleAssignments(databaseHelper).AddRoleAssignment(transaction, personId, roleId);
}

void SetSiteAddress(Transaction& transaction, Secrets::SecretsHelper& secrets) {
    secrets.AddSecret(transaction, Secrets::kMailSenderName, "Community Finder");
    secrets.AddSecret(transaction, Secrets::kMailSenderAddress, "site@example.org");
    secrets.AddSecret(transaction, Secrets::kWebsiteAddressLogin, "https://example.org/");
}

int64_t DbNowUs(Transaction& transaction) {
    return std::stoll(transaction.RunSqlStatementReturningOneValue("SELECT now_us()"));
}

std::vector<std::string> AlertDescriptions(Transaction& transaction, DatabaseHelper databaseHelper) {
    std::vector<std::string> descriptions;
    for (const KeyValueTable& alert :
         TableHelpers::AdminAlerts(databaseHelper).GetAdminAlertsSince(transaction, 0)) {
        descriptions.push_back(alert.at(std::string(DbSchema::kAdminAlertsDescription)));
    }
    return descriptions;
}

int64_t AddClaim(
    Transaction& transaction, DatabaseHelper databaseHelper, int64_t personId,
    const Feedback::ListingTarget& target, std::string_view status) {
    return TableHelpers::ListingClaims(databaseHelper).Insert(transaction, {
        { std::string(DbSchema::kListingClaimsPersonId), StringFromInt(personId) },
        { std::string(Feedback::ColumnFor(target.type)), StringFromInt(target.id) },
        { std::string(DbSchema::kListingClaimsRelationship),
          std::string(DbSchema::kListingClaimsRelationshipOwner) },
        { std::string(DbSchema::kListingClaimsStatus), std::string(status) },
    });
}

std::string ReportColumn(
    Transaction& transaction, DatabaseHelper databaseHelper, int64_t reportId, std::string_view column) {
    const KeyValueTable row = TableHelpers::ListingReports(databaseHelper).GetById(transaction, reportId);
    auto it = row.find(std::string(column));
    return it == row.end() ? std::string() : it->second;
}

}  // namespace FeedbackTest
