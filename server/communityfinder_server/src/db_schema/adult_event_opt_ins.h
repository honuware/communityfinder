#pragma once

#include "sql_util/schema/database_info.h"

namespace DbSchema {

	// EV7 — the members who turned on 18+ events, one row each. A row means "yes";
	// turning them off deletes it. It holds that and when, and nothing else: no
	// age, no birthday, no history.
	//
	// Who has a row is sensitive, so only that person may read or change it
	// (/api/event_preferences). The table stays off every admin list
	// (PopulateAdminMetadata, PopulateAllowedTables), out of the record-reference
	// counts, and out of the logs.
	//
	// For whoever merges two accounts (PL5 3): the merged account has a yes only
	// if the kept account had one. The other account's row goes with it, since a
	// yes is never carried to an account that didn't say it.
	inline constexpr std::string_view kAdultEventOptInsTable = "adult_event_opt_ins";
	inline constexpr std::string_view kAdultEventOptInsId = "id";
	// A real FK: the row goes when the account does.
	inline constexpr std::string_view kAdultEventOptInsPersonId = "person_id";
	inline constexpr std::string_view kAdultEventOptInsCreatedUs = "created_us";

	void MakeAdultEventOptInsTable(DatabaseInfo databaseInfo);

}  // namespace DbSchema
