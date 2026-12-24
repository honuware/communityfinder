#pragma once

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "business_logic/registry/registry_files.h"
#include "sql_util/schema/database_info.h"

namespace Registry {

// The slugs a file may use for a neighborhood, a scene and a category.
struct Vocabulary {
    std::set<std::string> neighborhoods;
    std::set<std::string> scenes;
    std::set<std::string> categories;
};

// What every new database is seeded with.
Vocabulary VocabularyFromSeed();

// Everything wrong with the files: every problem, not the first, in file order,
// then what the content rules say (content_rules.h).
// Empty means `load_registry` can load them. Needs no database: a column's fixed
// list comes from `databaseInfo`'s own checks, so the two can't disagree.
// `today` is Seattle's date, YYYY-MM-DD; no date in a file may be after it.
std::vector<RegistryProblem> CheckRegistry(
    const RegistryFiles& files, const Vocabulary& vocabulary,
    const DbSchema::DatabaseInfo& databaseInfo, std::string_view today);

// Only the neighborhood, scene and category slugs. The loader asks this again
// with the database's own lists, which a curator may have changed.
std::vector<RegistryProblem> CheckVocabulary(
    const RegistryFiles& files, const Vocabulary& vocabulary);

// Whether the text is a real calendar date, YYYY-MM-DD.
bool IsCalendarDate(std::string_view text);

// The date in Seattle now, YYYY-MM-DD.
std::string TodayInSeattle();

}  // namespace Registry
