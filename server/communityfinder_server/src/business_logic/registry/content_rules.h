#pragma once

#include <ostream>
#include <string>
#include <string_view>
#include <vector>

#include "business_logic/registry/registry_files.h"

// What a guide page, or a venue's profile, must contain (content_rules/*.json),
// and the excerpts its facts came from (content_evidence/*.json). data/README.md
// describes both for whoever writes them. Neither folder ever reaches a database,
// and nothing here reads the web: the excerpt is what's checked.
namespace Registry {

// One row of a rules file.
struct ContentRulesRow {
    bool profile = false;  // of `profiles`, so about a venue's profile
    std::string slug;
    std::string where;     // "content_rules/gd5-1.json pages[0] beat-the-freeze"
    const Json::JsonObject* values = nullptr;  // in the RegistryFiles it came from
};
std::vector<ContentRulesRow> ContentRulesRows(const RegistryFiles& files);

// Everything wrong with the two folders, and with each page and profile that has
// a rules row: every problem, not the first. A page without a row passes.
// Each message starts with the rule it's about, by its name in the README.
// CheckRegistry includes these.
std::vector<RegistryProblem> CheckContentRules(const RegistryFiles& files);

// Every key either file may hold, which the README's test goes by.
std::vector<std::string> ContentCheckKeys();

// What check_registry tells a person besides the problems. None of it is one.
struct ContentReport {
    std::vector<std::string> needsAPerson;       // "{slug}: {what}. Who: …. How: …."
    std::vector<std::string> recheckFirst;       // "{slug}: {refresh_first}"
    std::vector<std::string> linksNowPossible;   // "{slug}: {address}"
    std::vector<std::string> pagesWithoutRules;  // "{slug} ({file})"
};
ContentReport ContentReportOf(const RegistryFiles& files);
void PrintContentReport(const ContentReport& report, std::ostream& output);

}  // namespace Registry
