#include "business_logic/events/photo_visibility.h"

#include <string>
#include <utility>

#include <gtest/gtest.h>

#include "business_logic/events/adult_event_settings.h"
#include "db_schema/event_gallery_photos.h"
#include "db_schema/events.h"
#include "db_schema/series.h"
#include "db_schema/venues.h"
#include "sql_util/table_helpers/event_gallery_photos.h"
#include "sql_util/table_helpers/events.h"
#include "sql_util/table_helpers/series.h"
#include "test/src/util/database_test_helper.h"
#include "util/types.h"

// CM3 H15 — which rows' photos a signed-out visitor may read.
namespace Events {
namespace {

int64_t AddEventWithStatus(Transaction& transaction, DatabaseHelper databaseHelper,
                           std::string_view status) {
    return TableHelpers::Events(databaseHelper).AddEvent(transaction, {
        { std::string(DbSchema::kEventsTitle), "Sample Night" },
        { std::string(DbSchema::kEventsStartsAtUs), "1800000000000000" },
        { std::string(DbSchema::kEventsStatus), std::string(status) },
    });
}

int64_t AddGalleryRow(Transaction& transaction, DatabaseHelper databaseHelper,
                      std::string_view parentColumn, int64_t parentId) {
    return TableHelpers::EventGalleryPhotos(databaseHelper).AddGalleryPhoto(transaction, {
        { std::string(parentColumn), StringFromInt(parentId) },
        { std::string(DbSchema::kEventGalleryPhotosAltText), "The dance floor" },
        { std::string(DbSchema::kEventGalleryPhotosConsentConfirmedByPersonId), "1" },
        { std::string(DbSchema::kEventGalleryPhotosConsentConfirmedUs), "1700000000000000" },
    });
}

TEST(PhotoVisibilityTest, AnEventsPhotoIsPublicOnlyWithAPublicStatus) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AnEventsPhotoIsPublicOnlyWithAPublicStatus", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(databaseHelper);
        for (const auto& [status, isPublic] : { std::pair<std::string_view, bool>{ DbSchema::kEventsStatusApproved, true },
                                                std::pair<std::string_view, bool>{ DbSchema::kEventsStatusArchived, true },
                                                std::pair<std::string_view, bool>{ DbSchema::kEventsStatusPending, false },
                                                std::pair<std::string_view, bool>{ DbSchema::kEventsStatusRejected, false } }) {
            int64_t eventId = AddEventWithStatus(transaction, databaseHelper, status);
            EXPECT_EQ(IsPhotoRowPublic(databaseHelper, *secrets, transaction, DbSchema::kEventsTable, eventId), isPublic)
                << status;
        }
        EXPECT_FALSE(IsPhotoRowPublic(databaseHelper, *secrets, transaction, DbSchema::kEventsTable, 999999));
    });
}

TEST(PhotoVisibilityTest, AGalleryRowFollowsItsParent) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AGalleryRowFollowsItsParent", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(databaseHelper);
        int64_t seriesId = TableHelpers::Series(databaseHelper).AddSeries(transaction, {
            { std::string(DbSchema::kSeriesTitle), "Sample Night" },
            { std::string(DbSchema::kSeriesSlug), "sample-night" },
        });
        int64_t approved = AddEventWithStatus(transaction, databaseHelper, DbSchema::kEventsStatusApproved);
        int64_t pending = AddEventWithStatus(transaction, databaseHelper, DbSchema::kEventsStatusPending);

        auto isPublic = [&](int64_t row) {
            return IsPhotoRowPublic(databaseHelper, *secrets, transaction, DbSchema::kEventGalleryPhotosTable, row);
        };
        EXPECT_TRUE(isPublic(AddGalleryRow(transaction, databaseHelper,
                                           DbSchema::kEventGalleryPhotosSeriesId, seriesId)));
        EXPECT_TRUE(isPublic(AddGalleryRow(transaction, databaseHelper,
                                           DbSchema::kEventGalleryPhotosEventId, approved)));
        int64_t pendingRow =
            AddGalleryRow(transaction, databaseHelper, DbSchema::kEventGalleryPhotosEventId, pending);
        EXPECT_FALSE(isPublic(pendingRow));
        // A row that's gone (its parent's delete cascaded) leaves its photo
        // behind, and that photo isn't public.
        EXPECT_FALSE(isPublic(pendingRow + 1000));
    });
}

// Every other listed table is public row by row, as before H15; so is a series
// that isn't 18+, and an id with no row.
TEST(PhotoVisibilityTest, OtherTablesAreAlwaysPublic) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OtherTablesAreAlwaysPublic", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(databaseHelper);
        EXPECT_TRUE(IsPhotoRowPublic(databaseHelper, *secrets, transaction, DbSchema::kSeriesTable, 1));
        EXPECT_TRUE(IsPhotoRowPublic(databaseHelper, *secrets, transaction, DbSchema::kVenuesTable, 1));
    });
}

// EV7: an 18+ event's photo and gallery, by its own mark or its series', and an
// 18+ series' own, serve only while the site lists 18+ events.
TEST(PhotoVisibilityTest, AdultPhotosFollowTheSwitch) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AdultPhotosFollowTheSwitch", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(databaseHelper);
        TableHelpers::Events events(databaseHelper);
        const int64_t seriesId = TableHelpers::Series(databaseHelper).AddSeries(transaction, {
            { std::string(DbSchema::kSeriesTitle), "Rope Nights" },
            { std::string(DbSchema::kSeriesSlug), "rope-nights" },
            { std::string(DbSchema::kSeriesAdult), "true" },
        });
        const int64_t own = AddEventWithStatus(transaction, databaseHelper, DbSchema::kEventsStatusApproved);
        events.UpdateEvent(transaction, own, { { std::string(DbSchema::kEventsAdult), "true" } });
        const int64_t bySeries =
            AddEventWithStatus(transaction, databaseHelper, DbSchema::kEventsStatusApproved);
        events.UpdateEvent(transaction, bySeries, {
            { std::string(DbSchema::kEventsSeriesId), StringFromInt(seriesId) } });
        const int64_t pending = AddEventWithStatus(transaction, databaseHelper, DbSchema::kEventsStatusPending);
        events.UpdateEvent(transaction, pending, { { std::string(DbSchema::kEventsAdult), "true" } });

        const std::pair<std::string_view, int64_t> adultPhotos[] = {
            { DbSchema::kEventsTable, own },
            { DbSchema::kEventsTable, bySeries },
            { DbSchema::kSeriesTable, seriesId },
            { DbSchema::kEventGalleryPhotosTable,
              AddGalleryRow(transaction, databaseHelper, DbSchema::kEventGalleryPhotosEventId, own) },
            { DbSchema::kEventGalleryPhotosTable,
              AddGalleryRow(transaction, databaseHelper, DbSchema::kEventGalleryPhotosSeriesId, seriesId) },
        };
        for (bool listed : { false, true }) {
            SaveAdultEventSettings(*secrets, transaction, { listed });
            for (const auto& [table, id] : adultPhotos) {
                EXPECT_EQ(IsPhotoRowPublic(databaseHelper, *secrets, transaction, table, id), listed)
                    << table << " " << id;
            }
            EXPECT_FALSE(IsPhotoRowPublic(databaseHelper, *secrets, transaction,
                                          DbSchema::kEventsTable, pending));
        }
    });
}

}  // namespace
}  // namespace Events
