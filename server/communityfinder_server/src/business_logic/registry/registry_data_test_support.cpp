#include "business_logic/registry/registry_data_test_support.h"

#include <set>

#include <gtest/gtest.h>

#include "business_logic/registry/registry_files.h"
#include "business_logic/registry/registry_test_support.h"

void ExpectEnteredOrLeftOut(std::string_view kind, const std::vector<std::string>& slugs) {
    const Registry::RegistryFiles files = Registry::ReadRegistryFiles(RegistryTest::DataFolder());
    std::set<std::string> accountedFor;
    for (const Registry::RegistryRow& row : files.Rows(kind)) accountedFor.insert(row.Slug());
    if (kind == "pages") {
        for (const Registry::RegistryPage& page : files.pages) accountedFor.insert(page.Text("slug"));
    }
    for (const Registry::RegistryRow& row : files.Rows(Registry::kLeftOutArray)) {
        if (Registry::TextOf(row.values, "kind") == kind) accountedFor.insert(row.Slug());
    }
    for (const std::string& slug : slugs) {
        EXPECT_TRUE(accountedFor.contains(slug))
            << slug << " is neither in " << kind << " nor in left_out";
    }
}
