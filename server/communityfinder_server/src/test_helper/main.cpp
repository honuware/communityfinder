#include <iostream>
#include <memory>
#include <string>

#include <absl/flags/flag.h>
#include <absl/flags/parse.h>

#include "command_flags.h"
#include "command_registry.h"
#include "command_runner.h"
#include "console_colors.h"
#include "dashboard/dashboard.h"
#include "repl/repl.h"
#include "util/clock.h"

ABSL_FLAG(std::string, command, "", "Run a single command and exit (use 'help' to list)");
ABSL_FLAG(bool, repl, false, "Start in command-line mode (skip dashboard)");
ABSL_FLAG(bool, send_real_email, true, "Send real emails (use --nosend_real_email to capture instead)");

int main(int argc, char** argv) {
    absl::ParseCommandLine(argc, argv);
    TestHelper::EnableAnsiColors();

    bool sendRealEmail = absl::GetFlag(FLAGS_send_real_email);
    std::string command = absl::GetFlag(FLAGS_command);

    // HONUWARE_TEST_CLOCK (6b.2): rows a walkthrough sets up are dated on the
    // same clock its server runs on. Read before the first connection, which
    // carries the offset.
    try {
        Util::StartClockFromEnvironment();
    } catch (const std::exception& e) {
        TestHelper::Color::PrintError(e.what());
        return 1;
    }

    // Create the shared context
    std::cout << "Connecting to database...\n";
    std::unique_ptr<TestHelper::TestHelperContext> ctx;
    try {
        ctx = TestHelper::CreateContext(sendRealEmail);
    } catch (const std::exception& e) {
        TestHelper::Color::PrintError(std::string("Failed to connect to database: ") + e.what());
        return 1;
    }

    std::cout << "Connected to: " << ctx->databaseHelper.GetDatabaseName() << "\n";

    // Try to auto-login as the default user
    if (TestHelper::LoginAsUser(*ctx, "masonbendixen@gmail.com")) {
        std::cout << "Logged in as " << ctx->currentPersonName
                  << " (" << ctx->currentPersonEmail << ") ID:"
                  << ctx->currentPersonId << "\n";
    } else {
        TestHelper::Color::PrintWarning("Default user not found. Use 'login --email=X' to log in.");
    }

    // Mode 1: One-shot command
    if (!command.empty()) {
        return TestHelper::ExecuteCommand(*ctx, command, TestHelper::ArgsFromFlags());
    }

    // Mode 3: REPL only
    if (absl::GetFlag(FLAGS_repl)) {
        std::cout << "\n";
        TestHelper::RunRepl(*ctx);
        return 0;
    }

    // Mode 2: Dashboard (default)
    std::cout << "\n";
    return TestHelper::RunDashboard(*ctx);
}
