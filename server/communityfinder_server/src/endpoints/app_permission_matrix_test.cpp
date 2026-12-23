// 6b.1 of "Better using Claude for Agentic development": CommunityFinder's
// rows in honuware's permission matrix. honuware's route census
// (RouteCensusMatrixTest.EveryRouteAnswersEachCallerAsItsRowSays, which runs
// in this executable over every route it serves) sends each route as a
// signed-out caller, a member, a curator and an admin, and for a route that
// names a member's own row, as a member using another member's ids. A new
// endpoint fails it until it has a row here.

#include <cstdint>
#include <string>

#include <gtest/gtest.h>

#include "business_logic/create_app_tables.h"
#include "business_logic/create_framework_tables.h"
#include "business_logic/feedback/feedback_test_support.h"
#include "business_logic/feedback/listing_target.h"
#include "db_schema/event_submissions.h"
#include "db_schema/events.h"
#include "db_schema/listing_reports.h"
#include "db_schema/roles.h"
#include "endpoints/endpoint_test_helper.h"
#include "endpoints/route_census.h"
#include "endpoints/web_app.h"
#include "sql_util/table_helpers/event_submissions.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "util/types.h"

namespace {

using RouteCensus::Answer;
using RouteCensus::KnownBug;
using RouteCensus::OwnedRequest;
using RouteCensus::OwnedRow;
using RouteCensus::OwnedRowContext;
using RouteCensus::ProbedRow;
using RouteCensus::Row;
using RouteCensus::kAdminAccess;
using RouteCensus::kPublicAccess;
using RouteCensus::kSignedInAccess;
using RouteCensus::kStaffAccess;

// The callers hold the roles --recreate_database seeds: staff is a curator,
// the admin is honuware's admin role.
const RouteCensus::CallerRolesRegistrar g_appCallerRoles({
    [](Transaction& transaction, DatabaseHelper databaseHelper,
       DbSchema::DatabaseInfo databaseInfo) {
        PopulateFrameworkTables(transaction, databaseHelper, databaseInfo);
        PopulateAppTables(transaction, databaseHelper, databaseInfo);
    },
    { std::string(DbSchema::kRoleNameCurator) },
    { std::string(DbSchema::kRoleNameAdmin) },
});

// ---- The owner's rows -------------------------------------------------------
// Each makes a row the census's owner holds and returns its id, in a
// savepoint the census rolls back.

DatabaseHelper Database(OwnedRowContext& context) {
    return context.endpointHelper.GetWebApp().GetDatabaseHelper();
}

int64_t OwnerSubmission(OwnedRowContext& context) {
    return TableHelpers::EventSubmissions(Database(context)).AddSubmission(context.transaction, {
        { std::string(DbSchema::kEventSubmissionsSubmittedByPersonId),
          StringFromInt(context.ownerPersonId) } });
}

int64_t OwnerReport(OwnedRowContext& context) {
    KeyValueTable report = ListingTest::MakeReport("tip", "", 0);
    report[std::string(DbSchema::kListingReportsPersonId)] = StringFromInt(context.ownerPersonId);
    return TableHelpers::ListingReports(Database(context)).Insert(context.transaction, report);
}

int64_t OwnerClaim(OwnedRowContext& context) {
    const ListingTest::Listings listings = ListingTest::AddOneOfEach(context.transaction, Database(context));
    return FeedbackTest::AddClaim(
        context.transaction, Database(context), context.ownerPersonId,
        Feedback::ListingTarget{ TableHelpers::ListingTargetType::kOrganization, listings.organizationId },
        "pending");
}

RouteCensus::OwnedRowFactory Address(
    const std::string& before, int64_t (*make)(OwnedRowContext&), const std::string& after = "",
    const std::string& body = "{}") {
    return [=](OwnedRowContext& context) {
        return OwnedRequest{ before + std::to_string(make(context)) + after, body };
    };
}

const RouteCensus::MatrixRowRegistrar g_appMatrixRows({
    // Open to everyone. POST /api/listing_reports takes a tip from anyone
    // (signed in, it is sent as them); POST /api/photo_removal_requests is the
    // public "take my photo down" form.
    Row("GET", "/api/event_series", kPublicAccess),
    Row("GET", "/api/event_series/<string>", kPublicAccess),
    Row("GET", "/api/event_submissions/status", kPublicAccess),
    Row("GET", "/api/events/<int>", kPublicAccess),
    Row("GET", "/api/events/<int>/ical", kPublicAccess),
    Row("GET", "/api/events/feed.ics", kPublicAccess),
    Row("GET", "/api/events/past", kPublicAccess),
    Row("GET", "/api/events/settings", kPublicAccess),
    Row("GET", "/api/events/upcoming", kPublicAccess),
    Row("GET", "/api/guide/graveyard", kPublicAccess),
    Row("GET", "/api/guide/neighborhoods", kPublicAccess),
    Row("GET", "/api/guide/neighborhoods/<string>", kPublicAccess),
    Row("GET", "/api/guide/orgs", kPublicAccess),
    Row("GET", "/api/guide/orgs/<string>", kPublicAccess),
    Row("GET", "/api/guide/pages", kPublicAccess),
    Row("GET", "/api/guide/pages/<string>", kPublicAccess),
    Row("GET", "/api/guide/places", kPublicAccess),
    Row("GET", "/api/guide/places/<string>", kPublicAccess),
    Row("GET", "/api/guide/scenes", kPublicAccess),
    Row("GET", "/api/guide/scenes/<string>", kPublicAccess),
    Row("GET", "/api/guide/services", kPublicAccess),
    Row("GET", "/api/guide/venues", kPublicAccess),
    Row("GET", "/api/guide/venues/<string>", kPublicAccess),
    Row("GET", "/api/listing_reports/policy", kPublicAccess),
    Row("POST", "/api/listing_reports", kPublicAccess),
    Row("POST", "/api/photo_removal_requests", kPublicAccess),

    // Any signed-in member, about their own submissions, claims, reports and
    // event settings.
    Row("GET", "/api/event_preferences", kSignedInAccess),
    Row("GET", "/api/event_submissions/mine", kSignedInAccess),
    Row("GET", "/api/listing_claims/mine", kSignedInAccess),
    Row("GET", "/api/listing_reports/mine", kSignedInAccess),
    Row("POST", "/api/event_submissions", kSignedInAccess),
    Row("POST", "/api/listing_claims", kSignedInAccess),
    Row("POST", "/api/listing_reports/mine", kSignedInAccess),
    Row("PUT", "/api/event_preferences", kSignedInAccess),

    // Curators (staff) and admins.
    Row("GET", "/api/admin/event_gallery_settings", kStaffAccess),
    Row("GET", "/api/admin/event_submission_settings", kStaffAccess),
    Row("GET", "/api/admin/events/search", kStaffAccess),
    Row("GET", "/api/admin/feedback/claims", kStaffAccess),
    Row("GET", "/api/admin/feedback/email_pace", kStaffAccess),
    Row("GET", "/api/admin/feedback/reports", kStaffAccess),
    Row("GET", "/api/admin/feedback/summary", kStaffAccess),
    Row("GET", "/api/admin/past_event_settings", kStaffAccess),
    Row("POST", "/api/admin/event_gallery_photos", kStaffAccess),
    Row("POST", "/api/admin/feedback/claims/<int>/review", kStaffAccess),
    Row("POST", "/api/admin/feedback/reports", kStaffAccess),
    Row("POST", "/api/admin/feedback/reports/<int>/resolve", kStaffAccess),
    Row("POST", "/api/admin/ingest_events", kStaffAccess),
    Row("POST", "/api/admin/review_event/<int>", kStaffAccess),
    Row("POST", "/api/admin/review_submission/<int>", kStaffAccess),
    Row("PUT", "/api/admin/event_gallery_settings", kStaffAccess),
    Row("PUT", "/api/admin/event_submission_settings", kStaffAccess),
    Row("PUT", "/api/admin/feedback/email_pace", kStaffAccess),
    Row("PUT", "/api/admin/past_event_settings", kStaffAccess),

    // Admins only.
    Row("GET", "/api/admin/adult_event_settings", kAdminAccess),
    Row("GET", "/api/admin/feedback/settings", kAdminAccess),
    Row("GET", "/api/curation/record_references/<string>/<int>", kAdminAccess,
        "gated as a delete of the named table; the census's table only an admin may write"),
    Row("PATCH", "/api/admin/feedback/settings", kAdminAccess),
    Row("POST", "/api/admin/archive_past_events", kAdminAccess),
    Row("POST", "/api/admin/create_user", kAdminAccess),
    Row("POST", "/api/admin/expire_unreviewed_events", kAdminAccess),
    Row("POST", "/api/admin/notify_feedback_queue", kAdminAccess),
    Row("POST", "/api/admin/purge_old_feedback", kAdminAccess),
    Row("POST", "/api/admin/reset_password", kAdminAccess),
    Row("PUT", "/api/admin/adult_event_settings", kAdminAccess),

    // A member's own rows, sent by another member: "not found".
    OwnedRow("POST", "/api/event_submissions/<int>/withdraw", kSignedInAccess, Answer::NotFound,
             Address("/api/event_submissions/", OwnerSubmission, "/withdraw")),
    OwnedRow("POST", "/api/event_submissions/<int>/photo/<string>", kSignedInAccess, Answer::NotFound,
             Address("/api/event_submissions/", OwnerSubmission, "/photo/flyer")),
    OwnedRow("DELETE", "/api/event_submissions/<int>/photo", kSignedInAccess, Answer::NotFound,
             Address("/api/event_submissions/", OwnerSubmission, "/photo")),
    OwnedRow("PATCH", "/api/listing_claims/<int>", kSignedInAccess, Answer::NotFound,
             Address("/api/listing_claims/", OwnerClaim)),
    OwnedRow("DELETE", "/api/listing_claims/<int>", kSignedInAccess, Answer::NotFound,
             Address("/api/listing_claims/", OwnerClaim)),
    OwnedRow("PATCH", "/api/listing_reports/<int>", kSignedInAccess, Answer::NotFound,
             Address("/api/listing_reports/", OwnerReport)),
    OwnedRow("DELETE", "/api/listing_reports/<int>", kSignedInAccess, Answer::NotFound,
             Address("/api/listing_reports/", OwnerReport)),
});

}  // namespace
