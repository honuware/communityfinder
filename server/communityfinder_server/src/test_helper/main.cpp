#include <iostream>
#include <memory>
#include <string>

#include <absl/flags/flag.h>
#include <absl/flags/parse.h>

#include "command_registry.h"
#include "command_runner.h"
#include "console_colors.h"
#include "dashboard/dashboard.h"
#include "repl/repl.h"
#include "util/clock.h"

ABSL_FLAG(std::string, command, "", "Run a single command and exit (use 'help' to list)");
ABSL_FLAG(bool, repl, false, "Start in command-line mode (skip dashboard)");
ABSL_FLAG(bool, send_real_email, true, "Send real emails (use --nosend_real_email to capture instead)");

// Generic command flags (used in one-shot mode). Domain-specific flags get added
// alongside each phase's simulation commands.
ABSL_FLAG(std::string, email, "", "Email address");
ABSL_FLAG(std::string, key, "", "Generic key");
ABSL_FLAG(std::string, value, "", "Generic value");
ABSL_FLAG(std::string, table, "", "Table name (for peek)");
ABSL_FLAG(int64_t, limit, 0, "Row limit (for peek)");

// EV1 events commands (create-venue / create-event / ingest-demo / list-upcoming).
ABSL_FLAG(std::string, name, "", "Venue name (for create-venue); job name (for run-job)");
ABSL_FLAG(std::string, neighborhood, "", "Neighborhood slug (for create-venue, list-upcoming)");
ABSL_FLAG(std::string, title, "", "Event title (for create-event)");
ABSL_FLAG(std::string, starts_in_hours, "", "Hours from now the event starts (for create-event)");
ABSL_FLAG(std::string, venue_id, "", "Venue id (for create-event)");
ABSL_FLAG(std::string, status, "", "pending or approved (for create-event)");
ABSL_FLAG(bool, past, false, "Start that many hours ago instead (for create-event)");
ABSL_FLAG(bool, changed, false, "Send the edited demo batch (for ingest-demo)");
ABSL_FLAG(bool, approve, false, "Approve the demo events left pending (for ingest-demo)");
ABSL_FLAG(std::string, category, "", "Category slug filter (for list-upcoming)");
ABSL_FLAG(std::string, scene, "", "Scene tag slug filter (for list-upcoming)");

// EV3 submission commands (submit-event / list-submissions / submission-settings).
// submit-event also takes --title, --starts_in_hours and --venue_id above.
ABSL_FLAG(std::string, as, "", "Submitter email (for submit-event, list-submissions)");
ABSL_FLAG(std::string, dates, "", "How many weekly dates (for submit-event)");
ABSL_FLAG(std::string, paused, "", "true or false (for submission-settings)");
ABSL_FLAG(std::string, max_pending_dates, "", "Dates one person may have waiting (for submission-settings)");
ABSL_FLAG(std::string, max_submissions_per_day, "", "Submissions per person per 24 hours (for submission-settings)");

// EV4 jobs commands (run-job / create-alert / age-event). run-job takes --name above.
ABSL_FLAG(std::string, description, "", "What the alert says (for create-alert)");
ABSL_FLAG(std::string, id, "", "Event id (for age-event)");
ABSL_FLAG(std::string, hours_ago, "", "Hours ago the event now starts (for age-event)");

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
        // Build args from a few generic flags
        TestHelper::Args args;
        auto addStr = [&](const std::string& name, const std::string& val) {
            if (!val.empty()) args[name] = val;
        };

        addStr("email", absl::GetFlag(FLAGS_email));
        addStr("key", absl::GetFlag(FLAGS_key));
        addStr("value", absl::GetFlag(FLAGS_value));
        addStr("table", absl::GetFlag(FLAGS_table));
        int64_t limit = absl::GetFlag(FLAGS_limit);
        if (limit != 0) args["limit"] = std::to_string(limit);
        addStr("name", absl::GetFlag(FLAGS_name));
        addStr("neighborhood", absl::GetFlag(FLAGS_neighborhood));
        addStr("title", absl::GetFlag(FLAGS_title));
        addStr("starts_in_hours", absl::GetFlag(FLAGS_starts_in_hours));
        addStr("venue_id", absl::GetFlag(FLAGS_venue_id));
        addStr("status", absl::GetFlag(FLAGS_status));
        if (absl::GetFlag(FLAGS_past)) args["past"] = "true";
        if (absl::GetFlag(FLAGS_changed)) args["changed"] = "true";
        if (absl::GetFlag(FLAGS_approve)) args["approve"] = "true";
        addStr("category", absl::GetFlag(FLAGS_category));
        addStr("scene", absl::GetFlag(FLAGS_scene));
        addStr("as", absl::GetFlag(FLAGS_as));
        addStr("dates", absl::GetFlag(FLAGS_dates));
        addStr("paused", absl::GetFlag(FLAGS_paused));
        addStr("max_pending_dates", absl::GetFlag(FLAGS_max_pending_dates));
        addStr("max_submissions_per_day", absl::GetFlag(FLAGS_max_submissions_per_day));
        addStr("description", absl::GetFlag(FLAGS_description));
        addStr("id", absl::GetFlag(FLAGS_id));
        addStr("hours_ago", absl::GetFlag(FLAGS_hours_ago));

        return TestHelper::ExecuteCommand(*ctx, command, args);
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
