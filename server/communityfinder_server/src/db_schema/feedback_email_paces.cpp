#include "feedback_email_paces.h"

#include <string>

#include "db_schema/people.h"

namespace DbSchema {

	void MakeFeedbackEmailPacesTable(DatabaseInfo databaseInfo) {
		databaseInfo.AddTable(kFeedbackEmailPacesTable);
		databaseInfo.AddColumnPrimaryKey(
			kFeedbackEmailPacesTable,
			kFeedbackEmailPacesId,
			DB_TYPE_BIGSERIAL);
		databaseInfo.AddColumnForeignKeyRef(
			kPeopleTable, kPeopleId, kFeedbackEmailPacesTable, kFeedbackEmailPacesPersonId);
		// One row per worker. NOT NULL (the FK) plus a table-level UNIQUE.
		databaseInfo.AddUniqueConstraint(kFeedbackEmailPacesTable, kFeedbackEmailPacesPersonId);
		databaseInfo.AddColumnNotNullableWithDefault(
			kFeedbackEmailPacesTable,
			kFeedbackEmailPacesPace,
			DB_TYPE_STRING,
			"'" + std::string(kFeedbackEmailPacesPaceHourly) + "'");
		databaseInfo.AddCheckConstraint(
			kFeedbackEmailPacesTable,
			kFeedbackEmailPacesPaceCheck,
			std::string(kFeedbackEmailPacesPace) + " IN ('" +
				std::string(kFeedbackEmailPacesPaceEveryItem) + "', '" +
				std::string(kFeedbackEmailPacesPaceHourly) + "', '" +
				std::string(kFeedbackEmailPacesPaceDaily) + "', '" +
				std::string(kFeedbackEmailPacesPaceNone) + "')");
		databaseInfo.AddColumnNotNullableWithDefault(
			kFeedbackEmailPacesTable,
			kFeedbackEmailPacesToldThroughUs,
			DB_TYPE_BIGINT,
			kDatabaseInfoDefaultZero);
		databaseInfo.AddColumnNotNullableWithDefault(
			kFeedbackEmailPacesTable,
			kFeedbackEmailPacesLastSentUs,
			DB_TYPE_BIGINT,
			kDatabaseInfoDefaultZero);
		databaseInfo.AddColumnNotNullableWithDefault(
			kFeedbackEmailPacesTable,
			kFeedbackEmailPacesCreatedUs,
			DB_TYPE_BIGINT,
			kDatabaseInfoDefaultNow);
		databaseInfo.AddColumnNotNullableWithDefault(
			kFeedbackEmailPacesTable,
			kFeedbackEmailPacesUpdatedUs,
			DB_TYPE_BIGINT,
			kDatabaseInfoDefaultNow);
	}

}  // namespace DbSchema
