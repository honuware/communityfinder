#include "commands/sample_data_commands.h"

#include <iostream>
#include <string>
#include <string_view>

#include "business_logic/populate_sample_data.h"
#include "util/destructive_guard.h"

#include "command_runner.h"
#include "console_colors.h"

namespace TestHelper {

namespace {

constexpr std::string_view kScratchDatabasePrefix = "stream_";

int RunPopulateSampleData(TestHelperContext& ctx, Transaction& transaction, const Args&) {
    const std::string& databaseName = ctx.databaseHelper.GetDatabaseName();
    if (!IsSampleDataAllowed(databaseName)) {
        Color::PrintError("Sample data refused: " + databaseName + " isn't a scratch database ("
            + std::string(kScratchDatabasePrefix) + "*). Set "
            + std::string(kDestructiveAllowedEnvVar) + "=1 to add it anyway.");
        return 1;
    }
    const SampleDataReport report = PopulateSampleData(
        transaction, ctx.databaseHelper, FirstAdministratorPersonId(transaction));
    PrintSampleDataReport(report, std::cout);
    return 0;
}

}  // namespace

bool IsSampleDataAllowed(std::string_view databaseName) {
    return databaseName.substr(0, kScratchDatabasePrefix.size()) == kScratchDatabasePrefix
        || IsDestructiveAllowed();
}

void RegisterSampleDataCommands(CommandRegistry& registry) {
    // Named as the database helper's flag is, not with the hyphens of the other
    // commands: it's the same thing under both programs.
    registry.Register({
        "populate_sample_data", "psd", "Sample data",
        "Add the made-up guide and four weeks of events from today (safe to re-run)",
        {},
        RunPopulateSampleData
    });
}

}  // namespace TestHelper
