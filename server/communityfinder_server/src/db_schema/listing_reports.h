#pragma once

#include <cstddef>

#include "sql_util/database_access/transaction.h"
#include "sql_util/schema/database_info.h"

namespace DbSchema {

	// CM1 §1.1 — one row per thing someone told us: a report on a listing, a
	// tip about something we don't list, an owner's update or confirmation, or
	// a photo-removal request (CM1 OQ2). A report is a lead, never an edit
	// (pin-down 1): nothing here changes a listing by itself.
	//
	// What it's about is one nullable FK per kind of listing (the shared target
	// list, pinned with CM2), with a CHECK: a tip names none, every other kind
	// exactly one. Every FK cascades, so deleting a listing deletes its reports.
	//
	// Read by curators and admins through the feedback queue, and by developers
	// in Manage Data (pin-down 10; AD1): never on the public allowed_tables list. The reply address is never public (Contract 4).
	inline constexpr std::string_view kListingReportsTable = "listing_reports";
	inline constexpr std::string_view kListingReportsId = "id";
	inline constexpr std::string_view kListingReportsKind = "kind";
	inline constexpr std::string_view kListingReportsVenueId = "venue_id";
	inline constexpr std::string_view kListingReportsOrganizationId = "organization_id";
	inline constexpr std::string_view kListingReportsPlaceId = "place_id";
	inline constexpr std::string_view kListingReportsServiceListingId = "service_listing_id";
	inline constexpr std::string_view kListingReportsGuidePageId = "guide_page_id";
	inline constexpr std::string_view kListingReportsSeriesId = "series_id";
	inline constexpr std::string_view kListingReportsEventId = "event_id";
	// The page it was sent from, site-relative ("/guide/venues/the-cuff"), and
	// that page's title, as the photo-removal form sends them.
	inline constexpr std::string_view kListingReportsPagePath = "page_path";
	inline constexpr std::string_view kListingReportsPageTitle = "page_title";
	inline constexpr std::string_view kListingReportsMessage = "message";
	// Which photo, for photo_removal only: "photo 2 of 4 (…)".
	inline constexpr std::string_view kListingReportsPhoto = "photo";
	// "Since when?", for closed and moved only.
	inline constexpr std::string_view kListingReportsEffectiveDateUs = "effective_date_us";
	inline constexpr std::string_view kListingReportsReplyEmail = "reply_email";
	// A real FK: deleting an account deletes what it sent. Never set for a
	// health listing (pin-down 11).
	inline constexpr std::string_view kListingReportsPersonId = "person_id";
	// The sender holds an approved claim on the target, or on the series of
	// the event it names (pin-down 8).
	inline constexpr std::string_view kListingReportsFromOwner = "from_owner";
	// Sent signed in, even when person_id stays empty for a health listing.
	inline constexpr std::string_view kListingReportsFromMember = "from_member";
	inline constexpr std::string_view kListingReportsSource = "source";
	inline constexpr std::string_view kListingReportsStatus = "status";
	// EV1's reviewer columns, as events has them. A plain id, not an FK:
	// deleting a curator's account must not delete what they decided.
	inline constexpr std::string_view kListingReportsReviewedByPersonId = "reviewed_by_person_id";
	inline constexpr std::string_view kListingReportsReviewedUs = "reviewed_us";
	inline constexpr std::string_view kListingReportsReviewNotes = "review_notes";
	// The curator ticked "I checked the facts" and the listing was stamped.
	inline constexpr std::string_view kListingReportsVerifiedStamped = "verified_stamped";
	inline constexpr std::string_view kListingReportsCreatedUs = "created_us";
	inline constexpr std::string_view kListingReportsUpdatedUs = "updated_us";

	// Pin-down 2. The visitor picks one of the first four.
	inline constexpr std::string_view kListingReportsKindClosed = "closed";
	inline constexpr std::string_view kListingReportsKindMoved = "moved";
	inline constexpr std::string_view kListingReportsKindOutOfDate = "out_of_date";
	inline constexpr std::string_view kListingReportsKindNewInfo = "new_info";
	// From /tips, about something we don't list: no target.
	inline constexpr std::string_view kListingReportsKindTip = "tip";
	// From an approved claimant (pin-down 8).
	inline constexpr std::string_view kListingReportsKindOwnerUpdate = "owner_update";
	inline constexpr std::string_view kListingReportsKindOwnerConfirmed = "owner_confirmed";
	// From CM3's form only, never the report form (CM1 OQ2, §3.7).
	inline constexpr std::string_view kListingReportsKindPhotoRemoval = "photo_removal";

	inline constexpr std::string_view kListingReportsSourceSite = "site";
	// A curator pasted it in from a newsletter reply or an email (CM1 OQ10).
	inline constexpr std::string_view kListingReportsSourceNewsletter = "newsletter";
	inline constexpr std::string_view kListingReportsSourceEmail = "email";

	inline constexpr std::string_view kListingReportsStatusNew = "new";
	inline constexpr std::string_view kListingReportsStatusResolved = "resolved";
	inline constexpr std::string_view kListingReportsStatusDismissed = "dismissed";

	// The database's ceilings. The message's working limit is a site setting
	// (CM1 §3.8, 2,000 by default), never above this.
	inline constexpr size_t kListingReportsPagePathMaxLength = 300;
	inline constexpr size_t kListingReportsPageTitleMaxLength = 200;
	inline constexpr size_t kListingReportsMessageMaxLength = 5000;
	inline constexpr size_t kListingReportsPhotoMaxLength = 500;
	inline constexpr size_t kListingReportsReplyEmailMaxLength = 254;

	inline constexpr std::string_view kListingReportsKindCheck = "listing_reports_kind_check";
	inline constexpr std::string_view kListingReportsSourceCheck = "listing_reports_source_check";
	inline constexpr std::string_view kListingReportsStatusCheck = "listing_reports_status_check";
	inline constexpr std::string_view kListingReportsTargetCheck = "listing_reports_target";
	inline constexpr std::string_view kListingReportsEffectiveDateCheck = "listing_reports_effective_date_check";
	inline constexpr std::string_view kListingReportsLengthsCheck = "listing_reports_lengths_check";

	void MakeListingReportsTable(DatabaseInfo databaseInfo);

	// Called from CreateAppTables once the table exists; live databases only.
	void CreateListingReportsIndexes(Transaction& transaction);

}  // namespace DbSchema
