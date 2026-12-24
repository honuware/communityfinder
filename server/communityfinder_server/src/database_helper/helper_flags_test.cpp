#include "database_helper/helper_flags.h"

#include <string>

#include <gtest/gtest.h>

// Which of database_helper's flags go together. Named for --install_schema, the
// flag these rules were written for.
namespace {

TEST(InstallSchemaFlagsTest, EachModeIsFineAloneOrWithSampleData) {
    for (bool HelperFlags::*mode : { &HelperFlags::recreateDatabase, &HelperFlags::installSchema,
                                     &HelperFlags::migrate }) {
        HelperFlags flags;
        flags.*mode = true;
        EXPECT_EQ(HelperFlagsError(flags), "");
        flags.populateSampleData = true;
        EXPECT_EQ(HelperFlagsError(flags), "");
    }
    HelperFlags sampleDataOnly;
    sampleDataOnly.populateSampleData = true;
    EXPECT_EQ(HelperFlagsError(sampleDataOnly), "");
}

TEST(InstallSchemaFlagsTest, CannotBeCombinedWithRecreateOrMigrate) {
    HelperFlags withRecreate;
    withRecreate.installSchema = true;
    withRecreate.recreateDatabase = true;
    EXPECT_NE(HelperFlagsError(withRecreate), "");

    HelperFlags withMigrate;
    withMigrate.installSchema = true;
    withMigrate.migrate = true;
    EXPECT_NE(HelperFlagsError(withMigrate), "");

    // --force doesn't make the combination allowed.
    withMigrate.force = true;
    EXPECT_NE(HelperFlagsError(withMigrate), "");

    HelperFlags recreateAndMigrate;
    recreateAndMigrate.recreateDatabase = true;
    recreateAndMigrate.migrate = true;
    EXPECT_NE(HelperFlagsError(recreateAndMigrate), "");
}

TEST(InstallSchemaFlagsTest, NoFlagsPrintsTheUsageWithInstallSchemaInIt) {
    const std::string error = HelperFlagsError(HelperFlags());
    // The README's troubleshooting table quotes this line.
    EXPECT_EQ(error.substr(0, error.find('\n')),
              "Specify one of --recreate_database, --install_schema or --migrate, and/or "
              "--populate_sample_data.");
    EXPECT_NE(error.find("\n  --install_schema "), std::string::npos);
}

TEST(InstallSchemaFlagsTest, ForceGoesOnlyWithInstallSchema) {
    HelperFlags install;
    install.installSchema = true;
    install.force = true;
    EXPECT_EQ(HelperFlagsError(install), "");

    HelperFlags migrate;
    migrate.migrate = true;
    migrate.force = true;
    EXPECT_EQ(HelperFlagsError(migrate), "--force only goes with --install_schema.\n");
}

TEST(RegistryFlagsTest, CheckRunsAlone) {
    HelperFlags check;
    check.checkRegistry = true;
    EXPECT_EQ(HelperFlagsError(check), "");
    for (bool HelperFlags::*other : { &HelperFlags::recreateDatabase, &HelperFlags::installSchema,
                                      &HelperFlags::migrate, &HelperFlags::populateSampleData,
                                      &HelperFlags::force, &HelperFlags::loadRegistry }) {
        HelperFlags flags = check;
        flags.*other = true;
        EXPECT_EQ(HelperFlagsError(flags), "--check_registry runs alone.\n");
    }
}

TEST(RegistryFlagsTest, LoadIsFineAloneOrAfterAModeButNotWithSampleData) {
    HelperFlags load;
    load.loadRegistry = true;
    EXPECT_EQ(HelperFlagsError(load), "");
    for (bool HelperFlags::*mode : { &HelperFlags::recreateDatabase, &HelperFlags::installSchema,
                                     &HelperFlags::migrate }) {
        HelperFlags flags = load;
        flags.*mode = true;
        EXPECT_EQ(HelperFlagsError(flags), "");
        flags.populateSampleData = true;
        EXPECT_NE(HelperFlagsError(flags), "");
    }
    load.populateSampleData = true;
    EXPECT_NE(HelperFlagsError(load).find("--load_registry"), std::string::npos);
}

TEST(RegistryFlagsTest, TheUsageListsBoth) {
    const std::string usage = HelperFlagsError(HelperFlags());
    EXPECT_NE(usage.find("\n  --check_registry=<folder>"), std::string::npos);
    EXPECT_NE(usage.find("\n  --load_registry=<folder>"), std::string::npos);
}

}  // namespace
