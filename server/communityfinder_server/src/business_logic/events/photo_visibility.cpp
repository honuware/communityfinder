#include "business_logic/events/photo_visibility.h"

#include <string>

#include "business_logic/events/adult_event_settings.h"
#include "business_logic/events/event_helper.h"
#include "business_logic/events/event_visibility.h"
#include "db_schema/event_gallery_photos.h"
#include "db_schema/events.h"
#include "db_schema/series.h"
#include "sql_util/table_helpers/event_gallery_photos.h"
#include "sql_util/table_helpers/events.h"
#include "sql_util/table_helpers/series.h"

namespace Events {

namespace {

// Whether 18+ photos serve at all: they do wherever an 18+ page may open.
bool AdultPhotosServe(Secrets::SecretsHelper& secrets, Transaction& transaction) {
    EventVisibilitySettings settings;
    settings.adultEventsListed = LoadAdultEventSettings(secrets, transaction).listed;
    return AdultVisibilityFor(EventPlace::kOwnPage, {}, settings) != AdultVisibility::kHide;
}

bool IsAdultSeries(const DatabaseHelper& databaseHelper, Transaction& transaction,
                   const std::string& seriesId) {
    if (seriesId.empty()) {
        return false;
    }
    KeyValueTable series =
        TableHelpers::Series(databaseHelper).GetSeries(transaction, std::stoll(seriesId));
    return !series.empty() && series.at(std::string(DbSchema::kSeriesAdult)) == "t";
}

bool IsSeriesPublic(const DatabaseHelper& databaseHelper, Secrets::SecretsHelper& secrets,
                    Transaction& transaction, const std::string& seriesId) {
    return !IsAdultSeries(databaseHelper, transaction, seriesId)
        || AdultPhotosServe(secrets, transaction);
}

bool IsEventPublic(const DatabaseHelper& databaseHelper, Secrets::SecretsHelper& secrets,
                   Transaction& transaction, int64_t eventId) {
    KeyValueTable event = TableHelpers::Events(databaseHelper).GetEvent(transaction, eventId);
    if (event.empty() || !IsPublicEventStatus(event.at(std::string(DbSchema::kEventsStatus)))) {
        return false;
    }
    const bool adult = event.at(std::string(DbSchema::kEventsAdult)) == "t"
        || IsAdultSeries(databaseHelper, transaction,
                         event.at(std::string(DbSchema::kEventsSeriesId)));
    return !adult || AdultPhotosServe(secrets, transaction);
}

}  // namespace

bool IsPhotoRowPublic(const DatabaseHelper& databaseHelper, Secrets::SecretsHelper& secrets,
                      Transaction& transaction,
                      std::string_view tableName, int64_t tableItemId) {
    if (tableName == DbSchema::kEventsTable) {
        return IsEventPublic(databaseHelper, secrets, transaction, tableItemId);
    }
    if (tableName == DbSchema::kSeriesTable) {
        return IsSeriesPublic(databaseHelper, secrets, transaction, std::to_string(tableItemId));
    }
    if (tableName == DbSchema::kEventGalleryPhotosTable) {
        KeyValueTable row =
            TableHelpers::EventGalleryPhotos(databaseHelper).GetGalleryPhoto(transaction, tableItemId);
        if (row.empty()) {
            return false;
        }
        // NULL reads back as "".
        const std::string eventId = row.at(std::string(DbSchema::kEventGalleryPhotosEventId));
        if (!eventId.empty()) {
            return IsEventPublic(databaseHelper, secrets, transaction, std::stoll(eventId));
        }
        return IsSeriesPublic(databaseHelper, secrets, transaction,
                              row.at(std::string(DbSchema::kEventGalleryPhotosSeriesId)));
    }
    return true;
}

}  // namespace Events
