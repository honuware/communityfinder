#include "commands/registry_commands.h"

#include <iostream>
#include <optional>
#include <string>

#include "business_logic/registry/registry_command.h"

#include "command_runner.h"

namespace TestHelper {

namespace {

std::string Folder(const Args& args) {
    const auto folder = args.find("folder");
    return folder == args.end() ? "" : folder->second;
}

int RunCheckRegistry(TestHelperContext&, Transaction&, const Args& args) {
    return Registry::CheckRegistryCommand(Folder(args), std::cout);
}

int RunLoadRegistry(TestHelperContext& ctx, Transaction& transaction, const Args& args) {
    const std::optional<Registry::RegistryFiles> files =
        Registry::ReadGoodFiles(Folder(args), std::cout);
    if (!files) return 1;
    return Registry::LoadRegistryCommand(transaction, ctx.databaseHelper, *files, std::cout);
}

}  // namespace

void RegisterRegistryCommands(CommandRegistry& registry) {
    // Named as the database helper's flags are, as populate_sample_data is.
    registry.Register({
        "check_registry", "check-reg", "Registry",
        "Check the guide's content files and print every problem (reads no database)",
        {{ "--folder", "Folder of files (default: the data folder beside this program)", false }},
        RunCheckRegistry
    });
    registry.Register({
        "load_registry", "load-reg", "Registry",
        "Add the guide's listings that aren't there yet, and its pages as drafts",
        {{ "--folder", "Folder of files (default: the data folder beside this program)", false }},
        RunLoadRegistry
    });
}

}  // namespace TestHelper
