#pragma once

#include <cstddef>

#include "sql_util/database_access/transaction.h"
#include "sql_util/schema/database_info.h"

namespace DbSchema {

	// CM1 §1.2 — "this is mine": a signed-in member's claim on a venue,
	// organization, service listing or series (CM1 OQ5), decided by a curator.
	// An approved claim changes no listing. It marks the owner's later updates
	// as theirs (pin-down 8), and CM2 reads it to stop a business recommending
	// itself (HasApprovedClaim). No public badge (CM1 OQ6).
	//
	// Exactly one target, as listing_reports does it. One pending and one
	// approved claim at most per person per listing: a partial unique index per
	// target column (CreateListingClaimsIndexes), since DatabaseInfo has no
	// partial UNIQUE. A person can't make a second live claim themselves
	// (ClaimHelper::Submit); only a merge of two accounts leaves both. Several
	// people may hold approved claims on one listing.
	inline constexpr std::string_view kListingClaimsTable = "listing_claims";
	inline constexpr std::string_view kListingClaimsId = "id";
	// A real FK: deleting an account deletes its claims.
	inline constexpr std::string_view kListingClaimsPersonId = "person_id";
	inline constexpr std::string_view kListingClaimsVenueId = "venue_id";
	inline constexpr std::string_view kListingClaimsOrganizationId = "organization_id";
	inline constexpr std::string_view kListingClaimsServiceListingId = "service_listing_id";
	inline constexpr std::string_view kListingClaimsSeriesId = "series_id";
	inline constexpr std::string_view kListingClaimsRelationship = "relationship";
	// Which of pin-down 8's checks the claimant can do, and anything else that
	// helps the curator check.
	inline constexpr std::string_view kListingClaimsHowToVerify = "how_to_verify";
	inline constexpr std::string_view kListingClaimsStatus = "status";
	// A plain id, not an FK, as events has it.
	inline constexpr std::string_view kListingClaimsReviewedByPersonId = "reviewed_by_person_id";
	inline constexpr std::string_view kListingClaimsReviewedUs = "reviewed_us";
	// What the curator checked (CM1 OQ7), shown to the claimant on a rejection.
	inline constexpr std::string_view kListingClaimsReviewNotes = "review_notes";
	inline constexpr std::string_view kListingClaimsCreatedUs = "created_us";
	inline constexpr std::string_view kListingClaimsUpdatedUs = "updated_us";

	inline constexpr std::string_view kListingClaimsRelationshipOwner = "owner";
	inline constexpr std::string_view kListingClaimsRelationshipManager = "manager";
	inline constexpr std::string_view kListingClaimsRelationshipOrganizer = "organizer";
	inline constexpr std::string_view kListingClaimsRelationshipStaff = "staff";
	inline constexpr std::string_view kListingClaimsRelationshipOther = "other";

	inline constexpr std::string_view kListingClaimsStatusPending = "pending";
	inline constexpr std::string_view kListingClaimsStatusApproved = "approved";
	inline constexpr std::string_view kListingClaimsStatusRejected = "rejected";
	// A curator took back an approved claim. Kept for the record; the claimant
	// letting go of one deletes the row instead.
	inline constexpr std::string_view kListingClaimsStatusRevoked = "revoked";

	inline constexpr size_t kListingClaimsHowToVerifyMaxLength = 1000;

	inline constexpr std::string_view kListingClaimsRelationshipCheck = "listing_claims_relationship_check";
	inline constexpr std::string_view kListingClaimsStatusCheck = "listing_claims_status_check";
	inline constexpr std::string_view kListingClaimsExactlyOneTargetCheck = "listing_claims_exactly_one_target";
	inline constexpr std::string_view kListingClaimsHowToVerifyCheck = "listing_claims_how_to_verify_check";

	void MakeListingClaimsTable(DatabaseInfo databaseInfo);

	// Called from CreateAppTables once the table exists. The test harness never
	// runs it, so a test of those limits runs it in its own
	// transaction first (CREATE INDEX rolls back with the test).
	void CreateListingClaimsIndexes(Transaction& transaction);

}  // namespace DbSchema
