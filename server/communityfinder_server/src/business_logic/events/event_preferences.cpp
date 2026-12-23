#include "business_logic/events/event_preferences.h"

#include "business_logic/events/adult_event_settings.h"
#include "sql_util/table_helpers/adult_event_opt_ins.h"

namespace Events {

EventPreferences LoadEventPreferences(
    const DatabaseHelper& databaseHelper, Secrets::SecretsHelper& secrets,
    Transaction& transaction, int64_t personId) {
    return { TableHelpers::AdultEventOptIns(databaseHelper).Has(transaction, personId),
             LoadAdultEventSettings(secrets, transaction).listed };
}

std::optional<EventPreferences> SaveShowAdultEvents(
    const DatabaseHelper& databaseHelper, Secrets::SecretsHelper& secrets,
    Transaction& transaction, int64_t personId, bool show) {
    const bool listed = LoadAdultEventSettings(secrets, transaction).listed;
    if (show && !listed) {
        return std::nullopt;
    }
    TableHelpers::AdultEventOptIns optIns(databaseHelper);
    if (show) {
        optIns.Add(transaction, personId);
    } else {
        optIns.Remove(transaction, personId);
    }
    return EventPreferences{ show, listed };
}

AdultVisibility ResolveAdultVisibility(
    const DatabaseHelper& databaseHelper, Transaction& transaction, Auth::Session& session,
    EventPlace place, const EventVisibilitySettings& settings) {
    EventViewer viewer;
    // With the switch off nobody sees them, so the row isn't read.
    if (settings.adultEventsListed && session.IsLoggedIn()) {
        viewer.showsAdultEvents = TableHelpers::AdultEventOptIns(databaseHelper)
                                      .Has(transaction, session.GetPersonId());
    }
    return AdultVisibilityFor(place, viewer, settings);
}

}  // namespace Events
