#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "endpoints/endpoint_test_helper.h"
#include "endpoints/web_app.h"
#include "business_logic/app_seed_test_support.h"
#include "business_logic/auth/cookie_manager_test_util.h"
#include "business_logic/auth/person.h"
#include "business_logic/auth/server_config.h"
#include "db_schema/categories.h"
#include "db_schema/config_secrets.h"
#include "db_schema/event_gallery_photos.h"
#include "db_schema/event_sources.h"
#include "db_schema/event_submissions.h"
#include "db_schema/events.h"
#include "db_schema/guide_links.h"
#include "db_schema/guide_pages.h"
#include "db_schema/organizations.h"
#include "db_schema/people.h"
#include "db_schema/permissions.h"
#include "db_schema/places.h"
#include "db_schema/roles.h"
#include "db_schema/series.h"
#include "db_schema/service_listings.h"
#include "db_schema/venue_profiles.h"
#include "db_schema/venues.h"
#include "endpoints/events_endpoint_test_support.h"
#include "sql_util/table_helpers/people.h"
#include "sql_util/table_helpers/role_assignments.h"
#include "sql_util/table_helpers/roles.h"
#include "test/src/util/database_test_helper.h"
#include "util/error_codes.h"
#include "util/json_value.h"
#include "util/secrets/secret_keys.h"
#include "util/secrets/secrets_helper.h"
#include "util/secrets/secrets_helper_test_util.h"

// Generic/admin CRUD is honuware framework code (registered via
// RegisterFrameworkEndpoints since Phase 2), and the honuware component suite —
// composed against CommunityFinder's schema in communityfinder_tests — already
// exercises the machinery end to end: PopulateFrameworkTables' CRUD metadata
// (CreateFrameworkTablesTest.PopulateFrameworkTablesSeedsBaseline), add/get/
// update/delete (add_item_test / get_row_test / update_item_test /
// delete_item_test / get_table_rows_test), the password_hash redaction
// (GetRow/GetTableRowsPeopleHidesPasswordHash), config_secrets exclusion
// (GetRowConfigSecrets*Forbidden), and admin-vs-anonymous gating. These CF-side
// tests are the app's own coverage of the loop in its build: a full admin CRUD
// round-trip, the anonymous denial, CF's secrets-exclusion policy, and schema
// discovery. READS are a function of the caller's effective allowed-tables set
// (public `allowed_tables` for everyone, all `admin_top_level_tables` for the
// `admin` role, `admin_table_permissions` grants for everyone else), so an
// out-of-set read returns 400 ValidationError. WRITES (add_item,
// add_item_fetch_primary_key, update_item, and delete_item, which is POST only)
// also need write access: 401 signed out, 403 for a non-admin without a grant
// on the table — the public list lets anyone read a table, never change it
// (knottyyoga Beta feedback Phase 1.2).
namespace Endpoints {
namespace {

// Establishes an authenticated admin session on the test cookie manager, mirroring
// honuware's own endpoint-test pattern (platform get_row_test.cpp): create a
// fully-validated person, mint a session token, grant the `admin` role, and stamp
// the session_token cookie so every subsequent handle_full() runs as that logged-in
// admin. Returns the new person's id.
int64_t LoginAsAdmin(Transaction& transaction, TestDatabaseUtil& testDb,
                     EndpointTestHelper& helper, std::string_view email) {
    auto secrets = helper.GetSecretsHelper();
    // Without a session-duration secret the freshly-minted token reads as expired.
    secrets->AddSecret(transaction, Secrets::kAuthSessionMaxDuractioninMicros,
                       std::to_string(10LL * 60LL * 1000000LL));

    Auth::PersonHelper personHelper(testDb.GetDatabaseHelper());
    Auth::PersonInfo info{std::string(email), "Admin", "User"};
    personHelper.CreateFullyValidatedUser(transaction, info, "Password123!");

    std::string sessionToken;
    EXPECT_TRUE(personHelper.CreateSessionToken(
        transaction, secrets, info.email, sessionToken));

    TableHelpers::Roles roles(testDb.GetDatabaseHelper());
    int64_t adminRoleId = roles.AddRole(
        transaction, std::string(DbSchema::kRoleNameAdmin), "Administrator");

    TableHelpers::People people(testDb.GetDatabaseHelper());
    int64_t personId = std::stoll(
        people.LookupPersonByEmail(transaction, info.email)
            .at(std::string(DbSchema::kPeopleId)));

    TableHelpers::RoleAssignments roleAssignments(testDb.GetDatabaseHelper());
    roleAssignments.AddRoleAssignment(transaction, personId, adminRoleId);

    auto cookieManager = helper.GetCookieManagerTest();
    Auth::CookieProperties cookieProps;
    cookieProps.path = "/";
    cookieProps.sameSite = Auth::CookieSameSitePolicy::None;
    cookieManager->SetCookie("session_token", sessionToken, cookieProps);
    return personId;
}

// Drives one in-process request through the framework routes.
crow::response Handle(EndpointTestHelper& helper, crow::HTTPMethod method,
                      const std::string& url, const std::string& body = "") {
    crow::request req;
    req.method = method;
    req.url = url;
    req.body = body;
    crow::response resp;
    helper.GetWebApp().GetApp().handle_full(req, resp);
    return resp;
}

// Pulls a single cell out of a {sortedColumnNames, dataTable} CRUD read response.
// Returns "" when the row set is empty or the column is absent.
std::string CellValue(const Json::Value& body, std::string_view columnName) {
    const Json::JsonArray& columns = body["sortedColumnNames"].GetArray();
    const Json::JsonArray& rows = body["dataTable"].GetArray();
    if (rows.empty()) {
        return "";
    }
    const Json::JsonArray& firstRow = rows[0].GetArray();
    for (size_t i = 0; i < columns.size(); ++i) {
        if (columns[i].Get<std::string>() == columnName) {
            return firstRow[i].Get<std::string>();
        }
    }
    return "";
}

std::string AddRolesBody(std::string_view name, std::string_view description) {
    Json::Value body(Json::JsonObject{
        {"table_name", std::string(DbSchema::kRolesTable)},
        {"value", Json::Value(Json::JsonObject{
                      {std::string(DbSchema::kRolesName), std::string(name)},
                      {std::string(DbSchema::kRolesDescription),
                       std::string(description)},
                  })},
    });
    return body.ToString();
}

// The full generic-CRUD round-trip against a framework table, as a logged-in admin:
// create → read → update → read → delete → read-empty.
TEST(CommunityFinderCrudTest, AdminCanCrudFrameworkTableEndToEnd) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("CFAdminCrudLoop", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        // Register `roles` as an admin-editable table. In production this row comes
        // from PopulateFrameworkTables (create_database); the test DB carries schema
        // only, so the harness seeds the fixture like honuware's own CRUD tests.
        helper.AddAdminTopLevelTable(transaction, DbSchema::kRolesTable);
        LoginAsAdmin(transaction, testDb, helper, "crud-admin@example.com");

        // CREATE — add_item_fetch_primary_key returns the new row's primary key.
        crow::response addResp = Handle(
            helper, crow::HTTPMethod::Post, "/api/add_item_fetch_primary_key",
            AddRolesBody("content_editors", "Edits site content"));
        ASSERT_EQ(addResp.code, 200) << addResp.body;
        Json::Value addBody = Json::Value::FromText(addResp.body);
        const std::string newId = addBody[DbSchema::kRolesId].Get<std::string>();
        ASSERT_FALSE(newId.empty());

        // READ
        crow::response getResp = Handle(helper, crow::HTTPMethod::Get,
                                        "/api/get_row/roles/id/" + newId);
        ASSERT_EQ(getResp.code, 200) << getResp.body;
        Json::Value getBody = Json::Value::FromText(getResp.body);
        EXPECT_EQ(CellValue(getBody, DbSchema::kRolesName), "content_editors");
        EXPECT_EQ(CellValue(getBody, DbSchema::kRolesDescription),
                  "Edits site content");

        // UPDATE
        Json::Value updateBody(Json::JsonObject{
            {"table_name", std::string(DbSchema::kRolesTable)},
            {"value", Json::Value(Json::JsonObject{
                          {std::string(DbSchema::kRolesDescription),
                           std::string("Edits everything")}})},
            {"column_name", std::string(DbSchema::kRolesId)},
            {"column_value", newId},
        });
        crow::response updateResp = Handle(helper, crow::HTTPMethod::Post,
                                           "/api/update_item", updateBody.ToString());
        ASSERT_EQ(updateResp.code, 200) << updateResp.body;

        crow::response getResp2 = Handle(helper, crow::HTTPMethod::Get,
                                         "/api/get_row/roles/id/" + newId);
        Json::Value getBody2 = Json::Value::FromText(getResp2.body);
        EXPECT_EQ(CellValue(getBody2, DbSchema::kRolesDescription),
                  "Edits everything");

        // DELETE (POST only; a GET would skip the CSRF guard)
        crow::response deleteResp = Handle(helper, crow::HTTPMethod::Post,
                                           "/api/delete_item/roles/id/" + newId);
        ASSERT_EQ(deleteResp.code, 200) << deleteResp.body;

        crow::response getResp3 = Handle(helper, crow::HTTPMethod::Get,
                                         "/api/get_row/roles/id/" + newId);
        Json::Value getBody3 = Json::Value::FromText(getResp3.body);
        EXPECT_TRUE(getBody3["dataTable"].GetArray().empty())
            << "row should be gone after delete: " << getResp3.body;
    });
    Auth::ServerConfig::Shutdown();
}

// An anonymous caller cannot reach an admin-only table. The generic CRUD
// contract (honuware, Beta feedback 11.11): signed out, a table that isn't
// public is 401 NotAuthenticated, so the SPA can restore a session that ran
// out; signed in without access it is 400 ValidationError ("not an allowed
// table").
TEST(CommunityFinderCrudTest, AnonymousGenericCrudDenied) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("CFAnonCrudDenied", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        // No session cookie -> anonymous. `roles` is admin-only (not in the public
        // allowed_tables), so an anonymous read is refused.
        crow::response resp = Handle(helper, crow::HTTPMethod::Get,
                                     "/api/get_table_rows/roles");
        ASSERT_EQ(resp.code, 401) << resp.body;
        Json::Value body = Json::Value::FromText(resp.body);
        EXPECT_EQ(body["type"].Get<std::string>(), ErrorCodes::kNotAuthenticated);
    });
    Auth::ServerConfig::Shutdown();
}

// The real seed, in --recreate_database's order.
using AppSeedTest::SeedAsRecreateDatabaseDoes;

// EV1 OQ1 (Option A): the site reads the shared vocabularies — and venues —
// through the generic table reads rather than bespoke endpoints, so a signed-out
// visitor must get every seeded row. Runs the real seed, which is what puts
// these tables on the public allowed_tables list.
TEST(CommunityFinderCrudTest, AnonymousCanReadTheSeededVocabularies) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("CFAnonVocabularies", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        SeedAsRecreateDatabaseDoes(transaction, testDb);

        const std::pair<std::string, size_t> kExpectedRows[] = {
            {"categories", 12}, {"scene_tags", 11}, {"neighborhoods", 25},
            {"venues", 0}};
        for (const auto& [table, rowCount] : kExpectedRows) {
            crow::response resp = Handle(
                helper, crow::HTTPMethod::Get, "/api/get_table_rows/" + table);
            ASSERT_EQ(resp.code, 200) << table << ": " << resp.body;
            Json::Value body = Json::Value::FromText(resp.body);
            EXPECT_EQ(body["dataTable"].GetArray().size(), rowCount) << table;
        }
    });
    Auth::ServerConfig::Shutdown();
}

// The public list lets a signed-out visitor READ the vocabularies; it must not
// let them change one. Before the honuware write check, a signed-out POST to
// delete_item (then a GET) removed any row on the public list.
TEST(CommunityFinderCrudTest, AnonymousCannotChangeAPublicTable) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("CFAnonCannotWritePublic", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        SeedAsRecreateDatabaseDoes(transaction, testDb);

        crow::response before =
            Handle(helper, crow::HTTPMethod::Get, "/api/get_table_rows/categories");
        ASSERT_EQ(before.code, 200) << before.body;
        Json::Value beforeBody = Json::Value::FromText(before.body);
        const size_t rowCount = beforeBody["dataTable"].GetArray().size();
        const std::string firstId = CellValue(beforeBody, "id");
        ASSERT_FALSE(firstId.empty());

        crow::response deleteResp = Handle(helper, crow::HTTPMethod::Post,
                                           "/api/delete_item/categories/id/" + firstId);
        EXPECT_EQ(deleteResp.code, 401) << deleteResp.body;

        Json::Value updateBody(Json::JsonObject{
            {"table_name", std::string("categories")},
            {"value", Json::Value(Json::JsonObject{{"name", std::string("Vandalised")}})},
            {"column_name", std::string("id")},
            {"column_value", firstId},
        });
        crow::response updateResp = Handle(helper, crow::HTTPMethod::Post,
                                           "/api/update_item", updateBody.ToString());
        EXPECT_EQ(updateResp.code, 401) << updateResp.body;

        // Nothing changed.
        crow::response after =
            Handle(helper, crow::HTTPMethod::Get, "/api/get_table_rows/categories");
        ASSERT_EQ(after.code, 200) << after.body;
        Json::Value afterBody = Json::Value::FromText(after.body);
        EXPECT_EQ(afterBody["dataTable"].GetArray().size(), rowCount);
        EXPECT_EQ(after.body.find("Vandalised"), std::string::npos);
    });
    Auth::ServerConfig::Shutdown();
}

// The other half of OQ1: the events pipeline is NOT generically readable. A
// pending or rejected event, or a reviewer's notes, must never reach a
// signed-out visitor; approved events go public only through the events
// endpoints. Refused signed out as 401, per the generic contract.
TEST(CommunityFinderCrudTest, AnonymousCannotReadTheEventPipeline) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("CFAnonEventPipeline", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        SeedAsRecreateDatabaseDoes(transaction, testDb);

        for (const std::string table :
             {"events", "series", "event_sources", "event_category_assignments"}) {
            crow::response resp = Handle(
                helper, crow::HTTPMethod::Get, "/api/get_table_rows/" + table);
            EXPECT_EQ(resp.code, 401) << table << ": " << resp.body;
        }
    });
    Auth::ServerConfig::Shutdown();
}

// EV3 §4.3: curators read submissions in the generic CRUD editor — there is no
// bespoke list endpoint — through manage_events' admin_table_permissions row.
// Who submitted what is never public, so a signed-out visitor (401) and a
// plain member (400) are refused, per the generic contract.
TEST(CommunityFinderCrudTest, OnlyManageEventsReadsEventSubmissions) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("CFEventSubmissionsCrud", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        SeedAsRecreateDatabaseDoes(transaction, testDb);
        const std::string url =
            "/api/get_table_rows/" + std::string(DbSchema::kEventSubmissionsTable);

        crow::response signedOut = Handle(helper, crow::HTTPMethod::Get, url);
        EXPECT_EQ(signedOut.code, 401) << signedOut.body;

        int64_t memberId = EventsEndpointTest::SignIn(
            transaction, testDb, helper, "member@example.com", false);
        EventsEndpointTest::AddSubmission(transaction, testDb, helper, memberId, 1);
        crow::response member = Handle(helper, crow::HTTPMethod::Get, url);
        EXPECT_EQ(member.code, 400) << member.body;

        EventsEndpointTest::SignIn(transaction, testDb, helper, "curator@example.com", true);
        crow::response curator = Handle(helper, crow::HTTPMethod::Get, url);
        ASSERT_EQ(curator.code, 200) << curator.body;
        Json::Value body = Json::Value::FromText(curator.body);
        EXPECT_EQ(body["dataTable"].GetArray().size(), 1u);
    });
    Auth::ServerConfig::Shutdown();
}

// CommunityFinder policy: config_secrets is never exposed through the generic CRUD
// editor, even to an admin (community settings get their own admin surface in a
// later phase). The framework enforces this by omitting config_secrets from every
// allowed/admin table registry.
TEST(CommunityFinderCrudTest, AdminCannotReadConfigSecretsViaCrud) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("CFAdminConfigSecretsForbidden",
                            [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        // Give the admin a genuine admin table so we know admin CRUD is wired up...
        helper.AddAdminTopLevelTable(transaction, DbSchema::kRolesTable);
        LoginAsAdmin(transaction, testDb, helper, "secrets-admin@example.com");
        // ...yet config_secrets stays out of the generic editor.
        crow::response resp = Handle(helper, crow::HTTPMethod::Get,
                                     "/api/get_row/config_secrets/id/1");
        ASSERT_EQ(resp.code, 400) << resp.body;
        Json::Value body = Json::Value::FromText(resp.body);
        EXPECT_EQ(body["type"].Get<std::string>(), ErrorCodes::kValidationError);
    });
    Auth::ServerConfig::Shutdown();
}

// The response to a generic add of one row to `table`, as the curator editors in
// the admin portal send it (AD1).
crow::response AddRowAsCaller(EndpointTestHelper& helper, std::string_view table,
                              const Json::JsonObject& value) {
    Json::Value body(Json::JsonObject{
        {"table_name", std::string(table)},
        {"value", Json::Value(value)},
    });
    return Handle(helper, crow::HTTPMethod::Post, "/api/add_item_fetch_primary_key",
                  body.ToString());
}

using AppSeedTest::AssignSeededRole;
using EventsEndpointTest::SignInWithSeededRole;

// get_db_schema is Manage Data's: the whole schema of every table the caller
// reaches. Since honuware 6908d29 it takes manage_data (AD1), which only the
// seeded Developer role holds. Curators edit their tables in the admin
// portal's own editors, and an admin is not a developer by being an admin.
TEST(CommunityFinderCrudTest, OnlyTheDeveloperRoleGetsTheDbSchema) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("CFDeveloperGetDbSchema", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        SeedAsRecreateDatabaseDoes(transaction, testDb);
        auto schemaCode = [&] {
            return Handle(helper, crow::HTTPMethod::Get, "/api/get_db_schema").code;
        };

        SignInWithSeededRole(transaction, testDb, helper, "events@example.com",
                             DbSchema::kRoleNameCurator);
        EXPECT_EQ(schemaCode(), 403) << "an events curator";
        SignInWithSeededRole(transaction, testDb, helper, "guide@example.com",
                             DbSchema::kRoleNameGuideCurator);
        EXPECT_EQ(schemaCode(), 403) << "a guide curator";
        const int64_t adminId = SignInWithSeededRole(
            transaction, testDb, helper, "admin@example.com", DbSchema::kRoleNameAdmin);
        EXPECT_EQ(schemaCode(), 403) << "an admin who isn't a developer";

        AssignSeededRole(transaction, testDb, adminId, DbSchema::kRoleNameDeveloper);
        crow::response developer = Handle(helper, crow::HTTPMethod::Get, "/api/get_db_schema");
        ASSERT_EQ(developer.code, 200) << developer.body;
        // The tables a developer edits appear in the metadata.
        EXPECT_NE(developer.body.find(std::string(DbSchema::kPeopleTable)), std::string::npos);
        EXPECT_NE(developer.body.find(std::string(DbSchema::kRolesTable)), std::string::npos);
    });
    Auth::ServerConfig::Shutdown();
}

// GD4: Manage Data draws a dropdown for a column whose schema has enum_values.
// The test above holds that a curator is still refused the schema.
TEST(CommunityFinderCrudTest, TheDbSchemaOffersAFixedListsValues) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("CFSchemaEnumValues", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        SeedAsRecreateDatabaseDoes(transaction, testDb);
        // An admin reaches every table; the Developer role opens the schema.
        const int64_t personId = SignInWithSeededRole(
            transaction, testDb, helper, "developer@example.com", DbSchema::kRoleNameAdmin);
        AssignSeededRole(transaction, testDb, personId, DbSchema::kRoleNameDeveloper);

        crow::response response = Handle(helper, crow::HTTPMethod::Get, "/api/get_db_schema");
        ASSERT_EQ(response.code, 200) << response.body;

        // organizations' org_kind column, wherever the schema nests it.
        const Json::Value* orgKind = nullptr;
        std::function<void(const Json::Value&)> find = [&](const Json::Value& value) {
            const Json::Value* name = nullptr;
            if (value.HasChild("column_name", &name)
                && name->Get<std::string>() == DbSchema::kOrganizationsOrgKind) {
                orgKind = &value;
            }
            if (const Json::JsonArray* items = value.TryGetArray()) {
                for (const Json::Value& item : *items) find(item);
            } else if (const auto* children = value.TryGet<Json::JsonObject>()) {
                for (const auto& child : *children) find(child.second);
            }
        };
        const Json::Value schema =
            Json::detail::FromCrow(crow::json::load(response.body));
        find(schema);

        ASSERT_NE(orgKind, nullptr);
        EXPECT_EQ((*orgKind)["html_input_type"].Get<std::string>(), "enum");
        std::vector<std::string> offered;
        for (const Json::Value& value : (*orgKind)["enum_values"].GetArray()) {
            offered.push_back(value.Get<std::string>());
        }
        EXPECT_EQ(offered,
                  (std::vector<std::string>{
                      "sports-league", "chorus-performance", "club-hobby", "recovery", "faith",
                      "professional", "community-support", "social-meetup" }));
    });
    Auth::ServerConfig::Shutdown();
}

// CM3 §12.5 and OQ24, and AD1: the admin portal's curator editors read and
// write through the generic CRUD, so each seeded curator role's table grants
// (admin_table_permissions) must reach its own tables and the shared venues,
// and never the other curator's private tables or the framework's. Writes are
// what show it: venues and the vocabularies are public to read.
TEST(CommunityFinderCrudTest, EachCuratorRolesGrantsReachOnlyItsOwnTables) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("CFCuratorTableGrants", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        SeedAsRecreateDatabaseDoes(transaction, testDb);

        // Neither public (PopulateAllowedTables) nor the other curator's.
        const std::set<std::string> eventsOnly = {
            std::string(DbSchema::kEventsTable),
            std::string(DbSchema::kSeriesTable),
            std::string(DbSchema::kEventSourcesTable),
            std::string(DbSchema::kEventSubmissionsTable),
            std::string(DbSchema::kEventGalleryPhotosTable),
        };
        const std::set<std::string> guideOnly = {
            std::string(DbSchema::kVenueProfilesTable),
            std::string(DbSchema::kOrganizationsTable),
            std::string(DbSchema::kPlacesTable),
            std::string(DbSchema::kServiceListingsTable),
            std::string(DbSchema::kGuidePagesTable),
            std::string(DbSchema::kGuideLinksTable),
        };
        const std::set<std::string> frameworkOnly = {
            std::string(DbSchema::kPeopleTable),
            std::string(DbSchema::kRolesTable),
        };
        // A generic read's answer: 200 inside the caller's reach, 400 outside it.
        auto expectReads = [&](const std::set<std::string>& tables, int code,
                               std::string_view who) {
            for (const std::string& table : tables) {
                crow::response resp =
                    Handle(helper, crow::HTTPMethod::Get, "/api/get_table_rows/" + table);
                EXPECT_EQ(resp.code, code) << who << " reading " << table << ": " << resp.body;
            }
        };
        auto addVenue = [&](std::string_view name) {
            return AddRowAsCaller(helper, DbSchema::kVenuesTable,
                                  {{std::string(DbSchema::kVenuesName), std::string(name)}});
        };
        auto addCategory = [&](std::string_view slug) {
            return AddRowAsCaller(helper, DbSchema::kCategoriesTable, {
                {std::string(DbSchema::kCategoriesSlug), std::string(slug)},
                {std::string(DbSchema::kCategoriesDisplayName), std::string(slug)}});
        };
        auto addOrganization = [&](std::string_view slug) {
            return AddRowAsCaller(helper, DbSchema::kOrganizationsTable, {
                {std::string(DbSchema::kOrganizationsName), std::string(slug)},
                {std::string(DbSchema::kOrganizationsSlug), std::string(slug)},
                {std::string(DbSchema::kOrganizationsOrgKind),
                 std::string(DbSchema::kOrganizationsOrgKindClubHobby)}});
        };
        auto addSeries = [&](std::string_view slug) {
            return AddRowAsCaller(helper, DbSchema::kSeriesTable, {
                {std::string(DbSchema::kSeriesTitle), std::string(slug)},
                {std::string(DbSchema::kSeriesSlug), std::string(slug)}});
        };

        SignInWithSeededRole(transaction, testDb, helper, "events@example.com",
                             DbSchema::kRoleNameCurator);
        expectReads(eventsOnly, 200, "an events curator");
        expectReads(guideOnly, 400, "an events curator");
        expectReads(frameworkOnly, 400, "an events curator");
        crow::response series = addSeries("curated-series");
        EXPECT_EQ(series.code, 200) << series.body;
        crow::response venueByEvents = addVenue("Events Curator's Venue");
        EXPECT_EQ(venueByEvents.code, 200) << venueByEvents.body;
        crow::response category = addCategory("curated-category");
        EXPECT_EQ(category.code, 200) << category.body;
        crow::response orgByEvents = addOrganization("not-theirs");
        EXPECT_EQ(orgByEvents.code, 403) << orgByEvents.body;

        SignInWithSeededRole(transaction, testDb, helper, "guide@example.com",
                             DbSchema::kRoleNameGuideCurator);
        expectReads(guideOnly, 200, "a guide curator");
        expectReads(eventsOnly, 400, "a guide curator");
        expectReads(frameworkOnly, 400, "a guide curator");
        crow::response org = addOrganization("curated-club");
        EXPECT_EQ(org.code, 200) << org.body;
        crow::response venueByGuide = addVenue("Guide Curator's Venue");
        EXPECT_EQ(venueByGuide.code, 200) << venueByGuide.body;
        crow::response categoryByGuide = addCategory("not-theirs");
        EXPECT_EQ(categoryByGuide.code, 403) << categoryByGuide.body;
        crow::response seriesByGuide = addSeries("not-theirs");
        EXPECT_EQ(seriesByGuide.code, 403) << seriesByGuide.body;
    });
    Auth::ServerConfig::Shutdown();
}

}  // namespace
}  // namespace Endpoints
