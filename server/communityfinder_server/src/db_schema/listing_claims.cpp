#include "listing_claims.h"

#include <string>

#include "db_schema/people.h"
#include "organizations.h"
#include "series.h"
#include "service_listings.h"
#include "venues.h"

namespace DbSchema {

	void MakeListingClaimsTable(DatabaseInfo databaseInfo) {
		databaseInfo.AddTable(kListingClaimsTable);
		databaseInfo.AddColumnPrimaryKey(
			kListingClaimsTable,
			kListingClaimsId,
			DB_TYPE_BIGSERIAL);
		databaseInfo.AddColumnForeignKeyRef(
			kPeopleTable, kPeopleId, kListingClaimsTable, kListingClaimsPersonId);
		databaseInfo.AddColumnForeignKeyRefNullable(
			kVenuesTable, kVenuesId, kListingClaimsTable, kListingClaimsVenueId);
		databaseInfo.AddColumnForeignKeyRefNullable(
			kOrganizationsTable, kOrganizationsId, kListingClaimsTable, kListingClaimsOrganizationId);
		databaseInfo.AddColumnForeignKeyRefNullable(
			kServiceListingsTable, kServiceListingsId, kListingClaimsTable, kListingClaimsServiceListingId);
		databaseInfo.AddColumnForeignKeyRefNullable(
			kSeriesTable, kSeriesId, kListingClaimsTable, kListingClaimsSeriesId);
		databaseInfo.AddCheckConstraint(
			kListingClaimsTable,
			kListingClaimsExactlyOneTargetCheck,
			"num_nonnulls(" + std::string(kListingClaimsVenueId) + ", " +
				std::string(kListingClaimsOrganizationId) + ", " +
				std::string(kListingClaimsServiceListingId) + ", " +
				std::string(kListingClaimsSeriesId) + ") = 1");
		// No default: the claimant says how they're connected.
		databaseInfo.AddColumnSimple(
			kListingClaimsTable,
			kListingClaimsRelationship,
			DB_TYPE_STRING);
		databaseInfo.AddCheckConstraint(
			kListingClaimsTable,
			kListingClaimsRelationshipCheck,
			std::string(kListingClaimsRelationship) + " IN ('" +
				std::string(kListingClaimsRelationshipOwner) + "', '" +
				std::string(kListingClaimsRelationshipManager) + "', '" +
				std::string(kListingClaimsRelationshipOrganizer) + "', '" +
				std::string(kListingClaimsRelationshipStaff) + "', '" +
				std::string(kListingClaimsRelationshipOther) + "')");
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingClaimsTable,
			kListingClaimsHowToVerify,
			DB_TYPE_STRING,
			"''");
		databaseInfo.AddCheckConstraint(
			kListingClaimsTable,
			kListingClaimsHowToVerifyCheck,
			"char_length(" + std::string(kListingClaimsHowToVerify) + ") <= " +
				std::to_string(kListingClaimsHowToVerifyMaxLength));
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingClaimsTable,
			kListingClaimsStatus,
			DB_TYPE_STRING,
			"'" + std::string(kListingClaimsStatusPending) + "'");
		databaseInfo.AddCheckConstraint(
			kListingClaimsTable,
			kListingClaimsStatusCheck,
			std::string(kListingClaimsStatus) + " IN ('" +
				std::string(kListingClaimsStatusPending) + "', '" +
				std::string(kListingClaimsStatusApproved) + "', '" +
				std::string(kListingClaimsStatusRejected) + "', '" +
				std::string(kListingClaimsStatusRevoked) + "')");
		databaseInfo.AddColumnNullable(
			kListingClaimsTable,
			kListingClaimsReviewedByPersonId,
			DB_TYPE_BIGINT);
		databaseInfo.AddColumnNullable(
			kListingClaimsTable,
			kListingClaimsReviewedUs,
			DB_TYPE_BIGINT);
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingClaimsTable,
			kListingClaimsReviewNotes,
			DB_TYPE_STRING,
			"''");
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingClaimsTable,
			kListingClaimsCreatedUs,
			DB_TYPE_BIGINT,
			kDatabaseInfoDefaultNow);
		databaseInfo.AddColumnNotNullableWithDefault(
			kListingClaimsTable,
			kListingClaimsUpdatedUs,
			DB_TYPE_BIGINT,
			kDatabaseInfoDefaultNow);
	}

	void CreateListingClaimsIndexes(Transaction& transaction) {
		// One pending and one approved claim per person per listing. A rejected
		// or revoked claim doesn't count, so the person may claim again. The
		// status is in the key so that merging two accounts, one's claim pending
		// and the other's approved, keeps both: the merge drops the duplicate's
		// row wherever one of these would be broken. Each index also serves the
		// cascade when its listing is deleted.
		for (std::string_view column :
			 { kListingClaimsVenueId, kListingClaimsOrganizationId,
			   kListingClaimsServiceListingId, kListingClaimsSeriesId }) {
			transaction.RunSqlStatement(
				"CREATE UNIQUE INDEX IF NOT EXISTS listing_claims_one_each_" + std::string(column) +
				"_idx ON listing_claims (" + std::string(column) + ", person_id, status) WHERE " +
				std::string(column) + " IS NOT NULL AND status IN ('pending', 'approved')");
		}
		// "Listings you manage", and the cascade when an account is deleted.
		transaction.RunSqlStatement(
			"CREATE INDEX IF NOT EXISTS listing_claims_person_idx "
			"ON listing_claims (person_id)");
	}

}  // namespace DbSchema
