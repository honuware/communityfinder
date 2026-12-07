#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "business_logic/feedback/listing_target.h"
#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_access/transaction.h"

namespace Secrets {
class SecretsHelper;
}

// CM1 business-logic tests: confirmed people, roles holding a permission, the
// site's address, the database's clock, and admin alerts. Test-only
// (communityfinder_test_cases).
namespace FeedbackTest {

// A person with a confirmed email ("Cass Curator" unless named).
int64_t AddConfirmedPerson(
    Transaction& transaction, DatabaseHelper databaseHelper, std::string_view email,
    std::string_view firstName = "Cass", std::string_view lastName = "Curator");

// A role holding one permission, the permission created when it doesn't exist.
int64_t AddRoleWith(
    Transaction& transaction, DatabaseHelper databaseHelper, std::string_view roleName,
    std::string_view permissionName);

void AddToRole(Transaction& transaction, DatabaseHelper databaseHelper, int64_t personId, int64_t roleId);

// The From address "Community Finder <site@example.org>" and the site's
// address "https://example.org/".
void SetSiteAddress(Transaction& transaction, Secrets::SecretsHelper& secrets);

// now_us(): the wall clock the tables stamp created_us with.
int64_t DbNowUs(Transaction& transaction);

// Every admin alert's words, oldest first.
std::vector<std::string> AlertDescriptions(Transaction& transaction, DatabaseHelper databaseHelper);

// A claim already in `status` (approved unless said), straight into the table.
int64_t AddClaim(
    Transaction& transaction, DatabaseHelper databaseHelper, int64_t personId,
    const Feedback::ListingTarget& target, std::string_view status = "approved");

// One column of a listing_reports row, read back from the table.
std::string ReportColumn(
    Transaction& transaction, DatabaseHelper databaseHelper, int64_t reportId, std::string_view column);

}  // namespace FeedbackTest
