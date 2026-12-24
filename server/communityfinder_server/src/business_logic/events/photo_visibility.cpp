#include "business_logic/events/photo_visibility.h"

#include <string>

#include "business_logic/events/event_helper.h"
#include "business_logic/events/event_visibility.h"
#include "db_schema/event_gallery_photos.h"
#include "db_schema/events.h"
#include "db_schema/series.h"
#include "sql_util/table_helpers/event_gallery_photos.h"
#include "sql_util/table_helpers/events.h"

namespace Events {

namespace {

// 18+ photos serve wherever an 18+ page may open.
bool IsSeriesPublic(const DatabaseHelper& databaseHelper, Secrets::SecretsHelper& secrets,
                    Transaction& transaction, int64_t seriesId) {
    return !IsHiddenAdultListing(databaseHelper, secrets, transaction, DbSchema::kSeriesTable, seriesId);
}

bool IsEventPublic(const DatabaseHelper& databaseHelper, Secrets::SecretsHelper& secrets,
                   Transaction& transaction, int64_t eventId) {
    KeyValueTable event = TableHelpers::Events(databaseHelper).GetEvent(transaction, eventId);
    return !event.empty() && IsPublicEventStatus(event.at(std::string(DbSchema::kEventsStatus)))
        && !IsHiddenAdultListing(databaseHelper, secrets, transaction, DbSchema::kEventsTable, eventId);
}

}  // namespace

bool IsPhotoRowPublic(const DatabaseHelper& databaseHelper, Secrets::SecretsHelper& secrets,
                      Transaction& transaction,
                      std::string_view tableName, int64_t tableItemId) {
    if (tableName == DbSchema::kEventsTable) {
        return IsEventPublic(databaseHelper, secrets, transaction, tableItemId);
    }
    if (tableName == DbSchema::kSeriesTable) {
        return IsSeriesPublic(databaseHelper, secrets, transaction, tableItemId);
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
                              std::stoll(row.at(std::string(DbSchema::kEventGalleryPhotosSeriesId))));
    }
    return true;
}

}  // namespace Events
