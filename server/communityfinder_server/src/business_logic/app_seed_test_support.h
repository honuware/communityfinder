#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "test/src/util/database_test_helper.h"

// Test-only helpers for checking the app's seed and migrations against what
// --recreate_database really does. Shared by the seed, migration and generic
// CRUD tests so they can't drift apart.
namespace AppSeedTest {

// The seed exactly as --recreate_database runs it: the framework baseline
// first (it creates the Administrator role and the permissions the app's
// grants look up by name), then the app's rows.
void SeedAsRecreateDatabaseDoes(Transaction& transaction, TestDatabaseUtil& testDb);

// The permission names a role holds, sorted.
std::vector<std::string> PermissionsOfRole(Transaction& transaction, std::string_view roleName);

// The role's description, or "" when there's no such role.
std::string RoleDescription(Transaction& transaction, std::string_view roleName);

// Gives the person one of the roles --recreate_database seeds: honuware's
// admin and Developer, or the app's curator and guide_curator. A test that signs
// people in this way checks what the Roles page actually hands out. Run
// SeedAsRecreateDatabaseDoes first.
void AssignSeededRole(Transaction& transaction, TestDatabaseUtil& testDb, int64_t personId,
                      std::string_view roleName);

}  // namespace AppSeedTest
