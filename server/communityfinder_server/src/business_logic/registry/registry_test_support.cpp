#include "business_logic/registry/registry_test_support.h"

#include <atomic>
#include <chrono>
#include <fstream>
#include <system_error>

#include "business_logic/registry/registry_checker.h"
#include "db_schema/make_database_info.h"

namespace RegistryTest {

std::filesystem::path FixtureFolder(std::string_view name) {
    return std::filesystem::path(COMMUNITYFINDER_REGISTRY_FIXTURE_FOLDER) / std::string(name);
}

std::filesystem::path DataFolder() {
    return std::filesystem::path(COMMUNITYFINDER_DATA_FOLDER);
}

ScratchFolder::ScratchFolder(const std::map<std::string, std::string>& files) {
    static std::atomic<int> count{ 0 };
    path_ = std::filesystem::temp_directory_path()
        / ("communityfinder_registry_test_"
           + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_"
           + std::to_string(++count));
    std::filesystem::create_directories(path_);
    for (const auto& [name, contents] : files) {
        const std::filesystem::path file = path_ / name;
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << contents;
    }
}

ScratchFolder::~ScratchFolder() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
}

Registry::RegistryFiles ReadFiles(const std::map<std::string, std::string>& files) {
    return Registry::ReadRegistryFiles(ScratchFolder(files).Path());
}

std::vector<std::string> ProblemsOf(const Registry::RegistryFiles& files) {
    std::vector<std::string> lines;
    for (const Registry::RegistryProblem& problem : Registry::CheckRegistry(
             files, Registry::VocabularyFromSeed(), DbSchema::MakeDatabaseInfo("registry_test"),
             "2026-12-23")) {
        lines.push_back(Registry::ToString(problem));
    }
    return lines;
}

std::vector<std::string> ProblemsOf(const std::map<std::string, std::string>& files) {
    return ProblemsOf(ReadFiles(files));
}

}  // namespace RegistryTest
