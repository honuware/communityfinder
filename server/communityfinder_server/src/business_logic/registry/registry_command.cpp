#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "business_logic/registry/registry_command.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <system_error>
#include <vector>

#include "business_logic/app_database_config.h"
#include "business_logic/registry/content_rules.h"
#include "db_schema/make_database_info.h"

namespace Registry {

namespace {

std::string Joined(const std::vector<std::string>& values) {
    std::string joined;
    for (const std::string& value : values) joined += (joined.empty() ? "" : ", ") + value;
    return joined;
}

std::string Lower(std::string_view text) {
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower;
}

void PrintDifferences(const RegistryLoadReport::Group& group, std::ostream& output) {
    for (const std::string& slug : group.gainedProfile) {
        output << "    " << slug << " was there without a guide profile, and has one now\n";
    }
    for (const RegistryLoadReport::Difference& difference : group.different) {
        output << "    " << difference.slug << " is different from its file: "
               << Joined(difference.keys) << "\n";
    }
}

}  // namespace

std::filesystem::path ProgramFolder() {
#ifdef _WIN32
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    path.resize(length);
    return std::filesystem::path(path).parent_path();
#else
    return std::filesystem::read_symlink("/proc/self/exe").parent_path();
#endif
}

std::filesystem::path FindRegistryFolder(std::string_view text) {
    if (text.empty()) return ProgramFolder() / "data";
    const std::filesystem::path given{ std::string(text) };
    std::error_code error;
    if (given.is_relative() && !std::filesystem::is_directory(given, error)) {
        const std::filesystem::path beside = ProgramFolder() / given;
        if (std::filesystem::is_directory(beside, error)) return beside;
    }
    return given;
}

namespace {

struct CheckedFiles {
    RegistryFiles files;
    bool good = false;
};

// Reads and checks the folder, and prints the problems. Nothing when there is no
// folder to read.
std::optional<CheckedFiles> ReadAndCheck(std::string_view folder, std::ostream& output) {
    const std::filesystem::path path = FindRegistryFolder(folder);
    std::error_code error;
    // A folder without `registry` in it is some other folder, not an empty one.
    for (const std::filesystem::path& needed : { path, path / "registry" }) {
        if (!std::filesystem::is_directory(needed, error)) {
            output << "No registry folder at " << needed.string() << ".\n";
            return std::nullopt;
        }
    }
    CheckedFiles checked{ ReadRegistryFiles(path) };
    const std::vector<RegistryProblem> problems = CheckRegistry(
        checked.files, VocabularyFromSeed(), DbSchema::MakeDatabaseInfo(App::kDatabaseName),
        TodayInSeattle());
    checked.good = problems.empty();
    if (checked.good) return checked;
    output << "Registry files have " << problems.size()
           << (problems.size() == 1 ? " problem:\n" : " problems:\n");
    for (const RegistryProblem& problem : problems) output << ToString(problem) << "\n";
    return checked;
}

}  // namespace

std::optional<RegistryFiles> ReadGoodFiles(std::string_view folder, std::ostream& output) {
    std::optional<CheckedFiles> checked = ReadAndCheck(folder, output);
    if (!checked || !checked->good) return std::nullopt;
    return std::move(checked->files);
}

int CheckRegistryCommand(std::string_view folder, std::ostream& output) {
    const std::optional<CheckedFiles> checked = ReadAndCheck(folder, output);
    if (!checked) return 1;
    if (checked->good) PrintGoodFiles(checked->files, output);
    PrintContentReport(ContentReportOf(checked->files), output);
    return checked->good ? 0 : 1;
}

int LoadRegistryCommand(Transaction& transaction, DatabaseHelper databaseHelper,
                        const RegistryFiles& files, std::ostream& output) {
    try {
        PrintLoadReport(LoadRegistry(transaction, databaseHelper, files), output);
        return 0;
    } catch (const SampleDataPresent& error) {
        output << error.what() << "\n";
    } catch (const std::exception& error) {
        output << "Registry not loaded, nothing was changed.\n" << error.what() << "\n";
    }
    return 1;
}

void PrintGoodFiles(const RegistryFiles& files, std::ostream& output) {
    output << "Registry files are good: ";
    for (const ArrayRule& rule : ArrayRules()) {
        if (rule.table.empty()) continue;
        output << files.Rows(rule.name).size() << " " << Lower(rule.label) << ", ";
    }
    output << files.pages.size() << " pages. Left out: " << files.Rows(kLeftOutArray).size()
           << ".\n";
}

void PrintLoadReport(const RegistryLoadReport& report, std::ostream& output) {
    int added = 0;
    int alreadyThere = 0;
    for (const RegistryLoadReport::Group& group : report.groups) {
        added += group.added;
        alreadyThere += group.alreadyThere;
    }
    output << "Registry loaded: " << added << " added, " << alreadyThere << " already there.\n";
    for (const RegistryLoadReport::Group& group : report.groups) {
        if (group.added + group.alreadyThere == 0) continue;
        output << "  " << group.label << ": " << group.added << " added, " << group.alreadyThere
               << " already there\n";
        PrintDifferences(group, output);
    }
    if (report.feedSettingsLeftOut) {
        output << "  Feed settings left out (this database has no feed columns)\n";
    }
    output << "Guide pages: " << report.pages.added << " added as drafts, "
           << report.pages.alreadyThere << " already there.\n";
    PrintDifferences(report.pages, output);
    if (!report.drafts.empty()) {
        std::vector<std::string> drafts;
        for (const RegistryLoadReport::Draft& draft : report.drafts) {
            drafts.push_back(draft.slug + " (" + draft.file + ")");
        }
        output << "  Read and publish: " << Joined(drafts) << "\n";
    }
    output << "Left out on purpose: " << report.leftOut << ".\n";
}

}  // namespace Registry
