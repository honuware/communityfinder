#include "business_logic/events/adult_event_settings.h"

#include "business_logic/app_secret_keys.h"

namespace Events {

namespace {

constexpr std::string_view kStoredTrue = "true";
constexpr std::string_view kStoredFalse = "false";

}  // namespace

AdultEventSettings LoadAdultEventSettings(
    Secrets::SecretsHelper& secrets, Transaction& transaction) {
    return { secrets.LookupSecret(transaction, Secrets::kAdultEventsListed) == kStoredTrue };
}

AdultEventSettings SaveAdultEventSettings(
    Secrets::SecretsHelper& secrets, Transaction& transaction, const AdultEventSettings& settings) {
    secrets.AddSecret(transaction, Secrets::kAdultEventsListed,
                      settings.listed ? kStoredTrue : kStoredFalse);
    return LoadAdultEventSettings(secrets, transaction);
}

}  // namespace Events
