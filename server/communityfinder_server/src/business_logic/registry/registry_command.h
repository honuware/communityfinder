#pragma once

#include <filesystem>
#include <optional>
#include <ostream>
#include <string_view>

#include "business_logic/registry/registry_files.h"
#include "business_logic/registry/registry_loader.h"
#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_access/transaction.h"

// check_registry and load_registry, as both programs run them: the database
// helper's --check_registry and --load_registry, and the test helper's commands of
// the same names. Each prints what it did and returns the exit code: 0 when the
// files are good, or the load finished; 1 for anything else.
namespace Registry {

// The folder this program's own file is in.
std::filesystem::path ProgramFolder();

// The folder the text names: the program's own `data` when it's empty. A
// relative one is looked for from the current folder, then beside the program.
std::filesystem::path FindRegistryFolder(std::string_view text);

// Reads and checks the files, printing what's wrong with them. Nothing when
// something is, or there's no such folder.
std::optional<RegistryFiles> ReadGoodFiles(std::string_view folder, std::ostream& output);

// check_registry. Reads only the files, never a database.
int CheckRegistryCommand(std::string_view folder, std::ostream& output);

// load_registry, once ReadGoodFiles has passed the files. Nothing is changed
// unless it returns 0.
int LoadRegistryCommand(Transaction& transaction, DatabaseHelper databaseHelper,
                        const RegistryFiles& files, std::ostream& output);

// "Registry files are good: 58 venues, …, 12 pages. Left out: 9."
void PrintGoodFiles(const RegistryFiles& files, std::ostream& output);

void PrintLoadReport(const RegistryLoadReport& report, std::ostream& output);

}  // namespace Registry
