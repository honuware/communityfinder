#pragma once

#include <string_view>

#include "sql_util/database_access/transaction.h"
#include "util/secrets/secrets_helper.h"

namespace Events {

// EV7 — whether the site lists 18+ events at all. Off, an event marked 18+ isn't
// public anywhere. Kept in config_secrets (business_logic/app_secret_keys.h) and
// changed only through SaveAdultEventSettings, behind the administrators' Site
// settings page.

// The API's name for the setting.
inline constexpr std::string_view kAdultEventSettingListed = "adult_events_listed";
// Off until an administrator says so.
inline constexpr bool kAdultEventsListedDefault = false;

struct AdultEventSettings {
    bool listed = kAdultEventsListedDefault;
};

// Only the exact value "true" reads as on; a missing or bad value is off.
AdultEventSettings LoadAdultEventSettings(
    Secrets::SecretsHelper& secrets, Transaction& transaction);

// Returns the settings as they read after the save.
AdultEventSettings SaveAdultEventSettings(
    Secrets::SecretsHelper& secrets, Transaction& transaction, const AdultEventSettings& settings);

}  // namespace Events
