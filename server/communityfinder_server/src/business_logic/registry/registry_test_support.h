#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "business_logic/registry/registry_files.h"

// Test-only helpers for the registry's tests: the made-up fixture's folder, and
// small folders of files written by a test.
namespace RegistryTest {

// The copy of test/registry_fixture/{name} beside the test program.
std::filesystem::path FixtureFolder(std::string_view name);

// The copy of data/ beside the test program: the real files.
std::filesystem::path DataFolder();

// A folder of files that is there as long as this is.
class ScratchFolder {
public:
    // Relative path ("registry/a.json") to contents, written byte for byte.
    explicit ScratchFolder(const std::map<std::string, std::string>& files);
    ~ScratchFolder();
    ScratchFolder(const ScratchFolder&) = delete;
    ScratchFolder& operator=(const ScratchFolder&) = delete;

    const std::filesystem::path& Path() const { return path_; }

private:
    std::filesystem::path path_;
};

Registry::RegistryFiles ReadFiles(const std::map<std::string, std::string>& files);

// The checker's lines ("where: message") for these files, with the seeded
// vocabulary, on 2026-12-23.
std::vector<std::string> ProblemsOf(const Registry::RegistryFiles& files);
std::vector<std::string> ProblemsOf(const std::map<std::string, std::string>& files);

}  // namespace RegistryTest
