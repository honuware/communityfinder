#include "business_logic/events/adult_event_settings.h"

#include <string_view>

#include <gtest/gtest.h>

#include "business_logic/app_secret_keys.h"
#include "business_logic/app_secret_values.h"
#include "test/src/util/database_test_helper.h"

// EV7 — the site's 18+ switch.
namespace Events {
namespace {

TEST(AdultEventSettingsTest, AppSecretDefaultMatchesTheCodeDefault) {
    bool found = false;
    App::FillInAppSecretDefaults([&](std::string_view key, std::string_view value) {
        if (key == Secrets::kAdultEventsListed) {
            found = true;
            EXPECT_EQ(value, kAdultEventsListedDefault ? "true" : "false");
        }
    });
    EXPECT_TRUE(found);
}

TEST(AdultEventSettingsTest, OnlyTrueReadsAsListed) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OnlyTrueReadsAsListed", [&](Transaction& transaction) {
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(testDb.GetDatabaseHelper());
        EXPECT_FALSE(LoadAdultEventSettings(*secrets, transaction).listed);  // nothing stored
        for (std::string_view bad : { "", "TRUE", "1", "yes", " true" }) {
            secrets->AddSecret(transaction, Secrets::kAdultEventsListed, bad);
            EXPECT_FALSE(LoadAdultEventSettings(*secrets, transaction).listed) << bad;
        }
    });
}

TEST(AdultEventSettingsTest, SavesBothWays) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SavesBothWays", [&](Transaction& transaction) {
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(testDb.GetDatabaseHelper());
        EXPECT_TRUE(SaveAdultEventSettings(*secrets, transaction, { true }).listed);
        EXPECT_TRUE(LoadAdultEventSettings(*secrets, transaction).listed);
        EXPECT_FALSE(SaveAdultEventSettings(*secrets, transaction, { false }).listed);
        EXPECT_FALSE(LoadAdultEventSettings(*secrets, transaction).listed);
    });
}

}  // namespace
}  // namespace Events
