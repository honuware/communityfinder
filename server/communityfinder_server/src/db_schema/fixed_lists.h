#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "sql_util/schema/database_info.h"

namespace DbSchema {

	// A column that takes one of a fixed list of values, as its check constraint
	// says.
	struct FixedList {
		std::string table;
		std::string column;
		std::vector<std::string> values;  // In the order the check lists them.
		bool nullable = false;
	};

	// The fixed lists of `tables`, read from their check constraints: one for each
	// constraint whose whole expression is `column IN ('a', 'b', ...)`. A
	// constraint of any other shape is ignored (one that also allows NULL, or one
	// about more than one column). Table by table in the order given, and within a
	// table in the order its constraints were added.
	std::vector<FixedList> FixedLists(
		const DatabaseInfo& databaseInfo, const std::vector<std::string_view>& tables);

}  // namespace DbSchema
