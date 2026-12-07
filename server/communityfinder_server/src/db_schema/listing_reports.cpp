#include "listing_reports.h"

#include <string>

#include "db_schema/people.h"
#include "events.h"
#include "guide_pages.h"
#include "organizations.h"
#include "places.h"
#include "series.h"
#include "service_listings.h"
#include "venues.h"

namespace DbSchema {

	namespace {

	// The seven target columns, comma-separated, for num_nonnulls().
	std::string TargetColumns() {
		return std::string(kListingReportsVenueId) + ", " +
			std::string(kListingReportsOrganizationId) + ", " +
			std::string(kListingReportsPlaceId) + ", " +
			std::string(kListingReportsServiceListingId) + ", " +
			std::string(kListingReportsGuidePageId) + ", " +
			std::string(kListingReportsSeriesId) + ", " +
			std::string(kListingReportsEventId);
	}

	std::string MaxLength(std::string_view column, size_t maxLength) {
		return "char_length(" + std::string(column) + ") <= " + std::to_string(maxLength);
	}

	}  // namespace

	void MakeListingReportsTable(DatabaseInfo databaseInfo) {
		databaseInfo.AddTable(kListingReportsTable);
		databaseInfo.AddColumnPrimaryKey(
			kListingReportsTable,
			kListingReportsId,
			DB_TYPE_BIGSERIAL);
		// No default: every row says what kind it is.
		databaseInfo.AddColumnSimple(
			kListingReportsTable,
			kListingReportsKind,
			DB_TYPE_STRING);
		databaseInfo.AddCheckConstraint(
			kListingReportsTable,
			kListingReportsKindCheck,
			std::string(kListingReportsKind) + " IN ('" +
				std::string(kListingReportsKindClosed) + "', '" +
				std::string(kListingReportsKindMoved) + "', '" +
				std::string(kListingReportsKindOutOfDate) + "', '" +
				std::string(kListingReportsKindNewInfo) + "', '" +
				std::string(kListingReportsKindTip) + "', '" +
				std::string(kListingReportsKindOwnerUpdate) + "', '" +
				std::string(kListingReportsKindOwnerConfirmed) + "', '" +
				std::string(kListingReportsKindPhotoRemoval) + "')");

		// The shared target list (pinned with CM2), one real FK each.
		databaseInfo.AddColumnForeignKeyRefNullable(
			kVenuesTable, kVenuesId, kListingReportsTable, kListingReportsVenueId);
		databaseInfo.AddColumnForeignKeyRefNullable(
			kOrganizationsTable, kOrganizationsId, kListingReportsTable, kListingReportsOrganizationId);
		databaseInfo.AddColumnForeignKeyRefNullable(
			kPlacesTable, kPlacesId, kListingReportsTable, kListingReportsPlaceId);
		databaseInfo.AddColumnForeignKeyRefNullable(
			kServiceListingsTable, kServiceListingsId, kListingReportsTable, kListingReportsServiceListingId);
		databaseInfo.AddColumnForeignKeyRefNullable(
			kGuidePagesTable, kGuidePagesId, kListingReportsTable, kListingReportsGuidePageId);
		databaseInfo.AddColumnForeignKeyRefNullable(
			kSeriesTable, kSeriesId, kListingReportsTable, kListingReportsSeriesId);
		databaseInfo.AddColumnForeignKeyRefNullable(
			kEventsTable, kEventsId, kListingReportsTable, kListingReportsEventId);
		// Pin-down 3: a tip names nothing we list; everything else names exactly
		// one thing.
		databaseInfo.AddCheckConstraint(
			kListingReportsTable,
			kListingReportsTargetCheck,
			"num_nonnulls(" + TargetColumns() + ") = CASE WHEN " +
				std::string(kListingReportsKind) + " = '" +
				std::string(kListingReportsKindTip) + "' THEN 0 ELSE 1 END");

		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsPagePath,
			DB_TYPE_STRING,
			"''");
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsPageTitle,
			DB_TYPE_STRING,
			"''");
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsMessage,
			DB_TYPE_STRING,
			"''");
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsPhoto,
			DB_TYPE_STRING,
			"''");
		databaseInfo.AddColumnNullable(
			kListingReportsTable,
			kListingReportsEffectiveDateUs,
			DB_TYPE_BIGINT);
		// "Since when?" means something only for a closure or a move.
		databaseInfo.AddCheckConstraint(
			kListingReportsTable,
			kListingReportsEffectiveDateCheck,
			std::string(kListingReportsEffectiveDateUs) + " IS NULL OR " +
				std::string(kListingReportsKind) + " IN ('" +
				std::string(kListingReportsKindClosed) + "', '" +
				std::string(kListingReportsKindMoved) + "')");
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsReplyEmail,
			DB_TYPE_STRING,
			"''");
		databaseInfo.AddCheckConstraint(
			kListingReportsTable,
			kListingReportsLengthsCheck,
			MaxLength(kListingReportsPagePath, kListingReportsPagePathMaxLength) + " AND " +
				MaxLength(kListingReportsPageTitle, kListingReportsPageTitleMaxLength) + " AND " +
				MaxLength(kListingReportsMessage, kListingReportsMessageMaxLength) + " AND " +
				MaxLength(kListingReportsPhoto, kListingReportsPhotoMaxLength) + " AND " +
				MaxLength(kListingReportsReplyEmail, kListingReportsReplyEmailMaxLength));

		databaseInfo.AddColumnForeignKeyRefNullable(
			kPeopleTable, kPeopleId, kListingReportsTable, kListingReportsPersonId);
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsFromOwner,
			DB_TYPE_BOOL,
			kDatabaseInfoDefaultFalse);
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsFromMember,
			DB_TYPE_BOOL,
			kDatabaseInfoDefaultFalse);
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsSource,
			DB_TYPE_STRING,
			"'" + std::string(kListingReportsSourceSite) + "'");
		databaseInfo.AddCheckConstraint(
			kListingReportsTable,
			kListingReportsSourceCheck,
			std::string(kListingReportsSource) + " IN ('" +
				std::string(kListingReportsSourceSite) + "', '" +
				std::string(kListingReportsSourceNewsletter) + "', '" +
				std::string(kListingReportsSourceEmail) + "')");
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsStatus,
			DB_TYPE_STRING,
			"'" + std::string(kListingReportsStatusNew) + "'");
		databaseInfo.AddCheckConstraint(
			kListingReportsTable,
			kListingReportsStatusCheck,
			std::string(kListingReportsStatus) + " IN ('" +
				std::string(kListingReportsStatusNew) + "', '" +
				std::string(kListingReportsStatusResolved) + "', '" +
				std::string(kListingReportsStatusDismissed) + "')");
		databaseInfo.AddColumnNullable(
			kListingReportsTable,
			kListingReportsReviewedByPersonId,
			DB_TYPE_BIGINT);
		databaseInfo.AddColumnNullable(
			kListingReportsTable,
			kListingReportsReviewedUs,
			DB_TYPE_BIGINT);
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsReviewNotes,
			DB_TYPE_STRING,
			"''");
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsVerifiedStamped,
			DB_TYPE_BOOL,
			kDatabaseInfoDefaultFalse);
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsCreatedUs,
			DB_TYPE_BIGINT,
			kDatabaseInfoDefaultNow);
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingReportsTable,
			kListingReportsUpdatedUs,
			DB_TYPE_BIGINT,
			kDatabaseInfoDefaultNow);
	}

	void CreateListingReportsIndexes(Transaction& transaction) {
		// The queue (newest first within a status) and the purge (decided rows
		// older than the keeping period).
		transaction.RunSqlStatement(
			"CREATE INDEX IF NOT EXISTS listing_reports_status_created_idx "
			"ON listing_reports (status, created_us)");
		// "Your contributions", and the cascade when an account is deleted.
		transaction.RunSqlStatement(
			"CREATE INDEX IF NOT EXISTS listing_reports_person_idx "
			"ON listing_reports (person_id)");
		// Each target column, for the cascade when a listing is deleted.
		for (std::string_view column :
			 { kListingReportsVenueId, kListingReportsOrganizationId, kListingReportsPlaceId,
			   kListingReportsServiceListingId, kListingReportsGuidePageId,
			   kListingReportsSeriesId, kListingReportsEventId }) {
			transaction.RunSqlStatement(
				"CREATE INDEX IF NOT EXISTS listing_reports_" + std::string(column) +
				"_idx ON listing_reports (" + std::string(column) + ")");
		}
	}

}  // namespace DbSchema
