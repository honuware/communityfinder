#include "business_logic/feedback/feedback_settings.h"

#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/app_secret_keys.h"
#include "business_logic/app_secret_values.h"
#include "test/src/util/database_test_helper.h"
#include "util/types.h"

// CM1 §3.8 — the feedback settings, through the real config_secrets store (the
// test database starts with no rows in it).
namespace Feedback {
namespace {

const std::vector<const FeedbackNumberSetting*> kNumberSettings = {
    &kFeedbackKeepDaysRange,
    &kFeedbackMessageMaxLengthRange,
    &kFeedbackSignedOutVisitorHourlyRange,
    &kFeedbackSignedOutSiteHourlyRange,
    &kFeedbackMemberHourlyRange,
};

// The setting's value in `settings`, by which setting it is.
int64_t ValueOf(const FeedbackSettings& settings, const FeedbackNumberSetting* setting) {
    if (setting == &kFeedbackKeepDaysRange) return settings.keepDays;
    if (setting == &kFeedbackMessageMaxLengthRange) return settings.messageMaxLength;
    if (setting == &kFeedbackSignedOutVisitorHourlyRange) return settings.signedOutVisitorHourly;
    if (setting == &kFeedbackSignedOutSiteHourlyRange) return settings.signedOutSiteHourly;
    return settings.memberHourly;
}

FeedbackSettingsUpdate UpdateOf(const FeedbackNumberSetting* setting, int64_t value) {
    FeedbackSettingsUpdate update;
    if (setting == &kFeedbackKeepDaysRange) update.keepDays = value;
    else if (setting == &kFeedbackMessageMaxLengthRange) update.messageMaxLength = value;
    else if (setting == &kFeedbackSignedOutVisitorHourlyRange) update.signedOutVisitorHourly = value;
    else if (setting == &kFeedbackSignedOutSiteHourlyRange) update.signedOutSiteHourly = value;
    else update.memberHourly = value;
    return update;
}

TEST(FeedbackSettingsTest, NothingStoredReadsTheDefaults) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("NothingStoredReadsTheDefaults", [&](Transaction& transaction) {
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(testDb.GetDatabaseHelper());
        FeedbackSettings settings = LoadFeedbackSettings(*secrets, transaction);
        EXPECT_EQ(settings.keepDays, 365);
        EXPECT_TRUE(settings.acceptSignedOut);
        EXPECT_EQ(settings.messageMaxLength, 2000);
        EXPECT_EQ(settings.signedOutVisitorHourly, 5);
        EXPECT_EQ(settings.signedOutSiteHourly, 60);
        EXPECT_EQ(settings.memberHourly, 20);
    });
}

// Each end of each range saves and reads back.
TEST(FeedbackSettingsTest, EachEndOfEachRangeSaves) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("EachEndOfEachRangeSaves", [&](Transaction& transaction) {
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(testDb.GetDatabaseHelper());
        for (const FeedbackNumberSetting* setting : kNumberSettings) {
            for (int64_t value : { setting->min, setting->max }) {
                SaveFeedbackSettingsResult saved =
                    SaveFeedbackSettings(*secrets, transaction, UpdateOf(setting, value));
                ASSERT_TRUE(saved.ok) << setting->field << " " << value;
                EXPECT_EQ(ValueOf(saved.settings, setting), value) << setting->field;
                EXPECT_EQ(ValueOf(LoadFeedbackSettings(*secrets, transaction), setting), value)
                    << setting->field;
            }
        }
    });
}

// One past either end is refused with that setting's own code and name, and
// writes nothing at all, not even the other fields in the same save.
TEST(FeedbackSettingsTest, OutOfRangeNamesTheFieldAndWritesNothing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OutOfRangeNamesTheFieldAndWritesNothing", [&](Transaction& transaction) {
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(testDb.GetDatabaseHelper());
        for (const FeedbackNumberSetting* setting : kNumberSettings) {
            for (int64_t bad : { setting->min - 1, setting->max + 1 }) {
                FeedbackSettingsUpdate update = UpdateOf(setting, bad);
                update.acceptSignedOut = false;
                SaveFeedbackSettingsResult saved = SaveFeedbackSettings(*secrets, transaction, update);
                EXPECT_FALSE(saved.ok) << setting->field << " " << bad;
                EXPECT_EQ(saved.errorCode, setting->errorCode);
                EXPECT_EQ(saved.field, setting->field);
            }
            EXPECT_TRUE(secrets->LookupSecret(transaction, setting->field).empty()) << setting->field;
        }
        EXPECT_TRUE(secrets->LookupSecret(transaction, Secrets::kFeedbackAcceptSignedOut).empty());
    });
}

// A bad row reads as the default: blank, junk and out of range alike.
TEST(FeedbackSettingsTest, BadStoredValuesReadAsTheDefault) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("BadStoredValuesReadAsTheDefault", [&](Transaction& transaction) {
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(testDb.GetDatabaseHelper());
        for (const FeedbackNumberSetting* setting : kNumberSettings) {
            for (const std::string& bad :
                 { std::string(), std::string("a year"), std::string("30x"), std::string(" 30"),
                   StringFromInt(setting->min - 1), StringFromInt(setting->max + 1),
                   std::string("99999999999999999999") }) {
                secrets->AddSecret(transaction, setting->field, bad);
                EXPECT_EQ(ValueOf(LoadFeedbackSettings(*secrets, transaction), setting),
                          setting->defaultValue)
                    << setting->field << " \"" << bad << "\"";
            }
        }
    });
}

// Only "false" turns the switch off; "true" or anything else leaves it on.
TEST(FeedbackSettingsTest, OnlyFalseStoredTurnsSignedOutReportsOff) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OnlyFalseStoredTurnsSignedOutReportsOff", [&](Transaction& transaction) {
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(testDb.GetDatabaseHelper());
        for (std::string_view on : { "", "true", "no", "FALSE", "0", "false " }) {
            secrets->AddSecret(transaction, Secrets::kFeedbackAcceptSignedOut, on);
            EXPECT_TRUE(LoadFeedbackSettings(*secrets, transaction).acceptSignedOut)
                << "\"" << on << "\"";
        }
        secrets->AddSecret(transaction, Secrets::kFeedbackAcceptSignedOut, "false");
        EXPECT_FALSE(LoadFeedbackSettings(*secrets, transaction).acceptSignedOut);
    });
}

// Saving one setting leaves the others as they were.
TEST(FeedbackSettingsTest, SavingOneLeavesTheOthersAlone) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SavingOneLeavesTheOthersAlone", [&](Transaction& transaction) {
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(testDb.GetDatabaseHelper());
        FeedbackSettingsUpdate first;
        first.keepDays = 90;
        first.memberHourly = 10;
        ASSERT_TRUE(SaveFeedbackSettings(*secrets, transaction, first).ok);

        FeedbackSettingsUpdate second;
        second.acceptSignedOut = false;
        SaveFeedbackSettingsResult saved = SaveFeedbackSettings(*secrets, transaction, second);
        ASSERT_TRUE(saved.ok);
        EXPECT_FALSE(saved.settings.acceptSignedOut);
        EXPECT_EQ(saved.settings.keepDays, 90);
        EXPECT_EQ(saved.settings.memberHourly, 10);
        EXPECT_EQ(saved.settings.messageMaxLength, 2000);
        EXPECT_EQ(secrets->LookupSecret(transaction, Secrets::kFeedbackAcceptSignedOut), "false");
    });
}

// The seeded values and the read-side defaults are written in two places; this
// keeps them from drifting apart.
TEST(FeedbackSettingsTest, AppSecretDefaultsMatchTheCodeDefaults) {
    std::map<std::string, std::string> defaults;
    App::FillInAppSecretDefaults([&](std::string_view key, std::string_view value) {
        defaults[std::string(key)] = std::string(value);
    });
    for (const FeedbackNumberSetting* setting : kNumberSettings) {
        EXPECT_EQ(defaults[std::string(setting->field)], StringFromInt(setting->defaultValue))
            << setting->field;
    }
    EXPECT_EQ(defaults[std::string(Secrets::kFeedbackAcceptSignedOut)],
              kFeedbackAcceptSignedOutDefault ? "true" : "false");
}

}  // namespace
}  // namespace Feedback
