#include "adult_event_opt_ins.h"

#include "db_schema/people.h"

namespace DbSchema {

	void MakeAdultEventOptInsTable(DatabaseInfo databaseInfo) {
		databaseInfo.AddTable(kAdultEventOptInsTable);
		databaseInfo.AddColumnPrimaryKey(
			kAdultEventOptInsTable,
			kAdultEventOptInsId,
			DB_TYPE_BIGSERIAL);
		databaseInfo.AddColumnForeignKeyRef(
			kPeopleTable, kPeopleId, kAdultEventOptInsTable, kAdultEventOptInsPersonId);
		databaseInfo.AddUniqueConstraint(kAdultEventOptInsTable, kAdultEventOptInsPersonId);
		databaseInfo.AddColumnNotNullableWithDefault(
			kAdultEventOptInsTable,
			kAdultEventOptInsCreatedUs,
			DB_TYPE_BIGINT,
			kDatabaseInfoDefaultNow);
	}

}  // namespace DbSchema
