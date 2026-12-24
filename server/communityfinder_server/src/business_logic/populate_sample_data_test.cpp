#include "business_logic/populate_sample_data.h"

#include <cstdint>
#include <optional>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include "business_logic/app_seed_test_support.h"
#include "business_logic/create_app_tables.h"
#include "business_logic/create_framework_tables.h"
#include "business_logic/events/event_helper.h"
#include "business_logic/events/event_ical.h"
#include "business_logic/events/photo_visibility.h"
#include "business_logic/events/video_link.h"
#include "business_logic/guide/guide_helper.h"
#include "db_schema/event_gallery_photos.h"
#include "db_schema/events.h"
#include "db_schema/roles.h"
#include "db_schema/series.h"
#include "sql_util/database_access/transaction.h"
#include "test/src/util/database_test_helper.h"

// database_helper --populate_sample_data's body, run in a test transaction on
// top of the seed (it needs the vocabularies), as the live command runs it.
namespace {

constexpr int64_t kReviewerPersonId = 1;
// The four weeks the events land in, plus a day's slack: a clock change in
// between moves a wall-clock time by an hour against the UTC count.
constexpr int64_t kWindowUs = 29 * Events::kUsPerDay;

// Venues, organizations, places, services, guide pages and series.
constexpr int kSampleListingCount = 6 + 9 + 2 + 6 + 11 + 5;
// Fifteen one-offs (one left pending, one 18+), four dates each for three weekly
// series, and two hikes.
constexpr int kSampleEventCount = 15 + 3 * 4 + 2;

void Seed(Transaction& transaction, TestDatabaseUtil& testDb) {
    PopulateFrameworkTables(transaction, testDb.GetDatabaseHelper(), testDb.GetDatabaseInfo());
    PopulateAppTables(transaction, testDb.GetDatabaseHelper(), testDb.GetDatabaseInfo());
}

int64_t NowUs(Transaction& transaction) {
    return std::stoll(transaction.RunSqlStatementReturningOneValue("SELECT now_us()"));
}

int CountRows(Transaction& transaction, const std::string& sql) {
    return std::stoi(transaction.RunSqlStatementReturningOneValue(sql));
}

// CM3 (OQ22): four events and one series get a photo; one event a gallery of
// three; one event and one series the video.
constexpr int kSamplePhotoCount = 4 + 1;
constexpr int kSampleGalleryPhotoCount = 3;
constexpr int kSampleVideoCount = 2;

int64_t SampleEventId(Transaction& transaction, const std::string& key) {
    return std::stoll(transaction.RunSqlStatementReturningOneValue(
        "SELECT id FROM events WHERE external_key = $1", "sample-" + key));
}

}  // namespace

TEST(PopulateSampleDataTest, BuildsAGuideAndFourWeeksOfApprovedEvents) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("BuildsSampleData", [&](Transaction& transaction) {
        Seed(transaction, testDb);
        const int64_t nowUs = NowUs(transaction);

        SampleDataReport report =
            PopulateSampleData(transaction, testDb.GetDatabaseHelper(), kReviewerPersonId);

        EXPECT_TRUE(report.missingVocabulary.empty());
        EXPECT_EQ(report.listingsCreated, kSampleListingCount);
        EXPECT_EQ(report.listingsAlreadyThere, 0);
        EXPECT_EQ(report.eventsCreated, kSampleEventCount);
        EXPECT_EQ(report.eventsApproved, kSampleEventCount - 1);

        // The guide reads it as the pages will: the open venues in the
        // directory, the closed ones in the graveyard, published pages only.
        Guide::GuideHelper guide(testDb.GetDatabaseHelper());
        EXPECT_EQ(guide.GetVenuesDirectory(transaction, {}).size(), 5u);
        Guide::Graveyard graveyard = guide.GetGraveyard(transaction);
        ASSERT_EQ(graveyard.venues.size(), 1u);
        EXPECT_EQ(graveyard.venues[0].slug, "the-wren");
        ASSERT_EQ(graveyard.organizations.size(), 1u);
        EXPECT_EQ(graveyard.organizations[0].slug, "night-owls-book-club");
        std::optional<Guide::GuidePage> leather = guide.GetPublishedGuidePage(transaction, "leather");
        ASSERT_TRUE(leather.has_value());
        EXPECT_NE(leather->bodyMarkdown.find("](/guide/venues/iron-and-oak)"), std::string::npos);
        EXPECT_FALSE(guide.GetPublishedGuidePage(transaction, "insurance-and-costs").has_value());
        EXPECT_FALSE(guide.GetPublishedGuidePage(transaction, "beat-the-freeze").has_value());

        // Every approved event is public and in the next four weeks; the
        // pending one waits in the review queue.
        Events::UpcomingQuery query;
        query.toUs = nowUs + kWindowUs;
        Events::UpcomingEvents upcoming =
            Events::EventHelper(testDb.GetDatabaseHelper()).GetUpcomingPublic(transaction, query);
        // EV7: all but the 18+ one, which waits for the switch.
        ASSERT_EQ(upcoming.events.size(), static_cast<size_t>(kSampleEventCount - 2));
        for (const Events::PublicEvent& event : upcoming.events) {
            EXPECT_GT(event.startsAtUs, nowUs) << event.title;
            EXPECT_LT(event.startsAtUs, nowUs + kWindowUs) << event.title;
        }
        EXPECT_EQ(CountRows(transaction,
                            "SELECT COUNT(*) FROM events WHERE status = 'pending' "
                            "AND title = 'Open Mic (awaiting review)'"),
                  1);
    });
}

TEST(PopulateSampleDataTest, PutsTheSeriesOnTheirSeattleDaysAndTimes) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SeriesTimes", [&](Transaction& transaction) {
        Seed(transaction, testDb);
        PopulateSampleData(transaction, testDb.GetDatabaseHelper(), kReviewerPersonId);

        // Read back in Seattle time: Thursday 6 PM, every one, on either side
        // of a clock change. Four distinct dates, a week apart.
        const std::string zone(Events::kEventsTimeZone);
        StringTable rows = transaction.RunSqlStatementReturningStringTable(
            "SELECT EXTRACT(DOW FROM to_timestamp(e.starts_at_us / 1000000.0) AT TIME ZONE $1)::int,"
            " to_char(to_timestamp(e.starts_at_us / 1000000.0) AT TIME ZONE $1, 'HH24:MI'),"
            " to_char(to_timestamp(e.starts_at_us / 1000000.0) AT TIME ZONE $1, 'YYYY-MM-DD')"
            " FROM events e JOIN series s ON s.id = e.series_id"
            " WHERE s.slug = 'bear-happy-hour' ORDER BY e.starts_at_us",
            zone);
        ASSERT_EQ(rows.size(), 4u);
        for (size_t index = 0; index < rows.size(); ++index) {
            EXPECT_EQ(rows[index][0], "4");
            EXPECT_EQ(rows[index][1], "18:00");
            if (index > 0) EXPECT_NE(rows[index][2], rows[index - 1][2]);
        }
    });
}

TEST(PopulateSampleDataTest, HasSampleDataSeesItsFeedOrAnyOfItsVenues) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("HasSampleData", [&](Transaction& transaction) {
        AppSeedTest::SeedAsRecreateDatabaseDoes(transaction, testDb);
        EXPECT_FALSE(HasSampleData(transaction));
        PopulateSampleData(transaction, testDb.GetDatabaseHelper(), 1);
        EXPECT_TRUE(HasSampleData(transaction));

        // Its feed switched off is still its feed.
        transaction.RunSqlStatement("UPDATE event_sources SET enabled = false");
        EXPECT_TRUE(HasSampleData(transaction));
        // One of its venues is enough.
        transaction.RunSqlStatement("DELETE FROM event_sources");
        transaction.RunSqlStatement("DELETE FROM venue_profiles WHERE slug <> 'the-wren'");
        EXPECT_TRUE(HasSampleData(transaction));
        transaction.RunSqlStatement("DELETE FROM venue_profiles");
        EXPECT_FALSE(HasSampleData(transaction));
    });
}

TEST(PopulateSampleDataTest, ARerunTheSameDayAddsNothing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("Rerun", [&](Transaction& transaction) {
        Seed(transaction, testDb);
        PopulateSampleData(transaction, testDb.GetDatabaseHelper(), kReviewerPersonId);
        const int venues = CountRows(transaction, "SELECT COUNT(*) FROM venues");
        const int links = CountRows(transaction, "SELECT COUNT(*) FROM guide_links");

        SampleDataReport again =
            PopulateSampleData(transaction, testDb.GetDatabaseHelper(), kReviewerPersonId);

        EXPECT_EQ(again.listingsCreated, 0);
        EXPECT_EQ(again.listingsAlreadyThere, kSampleListingCount);
        EXPECT_EQ(again.eventsCreated, 0);
        EXPECT_EQ(again.eventsUnchanged, kSampleEventCount);
        EXPECT_EQ(again.eventsApproved, 0);
        EXPECT_EQ(CountRows(transaction, "SELECT COUNT(*) FROM venues"), venues);
        EXPECT_EQ(CountRows(transaction, "SELECT COUNT(*) FROM guide_links"), links);
        EXPECT_EQ(CountRows(transaction, "SELECT COUNT(*) FROM events"), kSampleEventCount);
    });
}

TEST(PopulateSampleDataTest, ALaterRunMovesTheEventsAlongAndApprovesThemAgain) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("LaterRun", [&](Transaction& transaction) {
        Seed(transaction, testDb);
        PopulateSampleData(transaction, testDb.GetDatabaseHelper(), kReviewerPersonId);
        // As if the first run were a week ago: every sample event a week
        // earlier than this run will put it.
        transaction.RunSqlStatement(
            "UPDATE events SET starts_at_us = starts_at_us - $1::bigint,"
            " ends_at_us = ends_at_us - $1::bigint",
            std::to_string(7 * Events::kUsPerDay));

        SampleDataReport later =
            PopulateSampleData(transaction, testDb.GetDatabaseHelper(), kReviewerPersonId);

        EXPECT_EQ(later.eventsCreated, 0);
        EXPECT_EQ(later.eventsUpdated, kSampleEventCount);
        // Moving a start sends an approved event back to pending; the run
        // approves it again. The one meant to wait stays pending.
        EXPECT_EQ(later.eventsApproved, kSampleEventCount - 1);
        EXPECT_EQ(CountRows(transaction, "SELECT COUNT(*) FROM events"), kSampleEventCount);
        EXPECT_EQ(CountRows(transaction, "SELECT COUNT(*) FROM events WHERE status = 'pending'"), 1);
        EXPECT_EQ(CountRows(transaction,
                            "SELECT COUNT(*) FROM events WHERE starts_at_us <= now_us()"),
                  0);
    });
}

// --- CM3 (OQ22): photos, a gallery and the video ------------------------------

TEST(PopulateSampleDataTest, AddsPhotosAGalleryAndTheVideoThatThePagesShow) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SampleMedia", [&](Transaction& transaction) {
        Seed(transaction, testDb);
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();

        SampleDataReport report = PopulateSampleData(transaction, databaseHelper, kReviewerPersonId);

        EXPECT_EQ(report.photosAdded, kSamplePhotoCount);
        EXPECT_EQ(report.galleryPhotosAdded, kSampleGalleryPhotoCount);
        EXPECT_EQ(report.videosAdded, kSampleVideoCount);
        EXPECT_EQ(report.mediaAlreadyThere, 0);
        EXPECT_FALSE(report.gallerySkippedNoReviewer);

        Events::EventHelper events(databaseHelper);
        // The craft fair: its own photo, and a public gallery of three with
        // the consent recorded against the reviewer.
        const int64_t fairId = SampleEventId(transaction, "queer-craft-fair");
        std::optional<Events::EventDetail> fair = events.GetEventDetail(transaction, fairId);
        ASSERT_TRUE(fair.has_value());
        EXPECT_EQ(fair->status, DbSchema::kEventsStatusApproved);
        ASSERT_TRUE(fair->event.photo.has_value());
        EXPECT_EQ(fair->event.photo->table, DbSchema::kEventsTable);
        ASSERT_EQ(fair->gallery.size(), static_cast<size_t>(kSampleGalleryPhotoCount));
        for (const Events::GalleryPhoto& photo : fair->gallery) {
            EXPECT_FALSE(photo.altText.empty());
            EXPECT_EQ(photo.credit, "Sample art");
            EXPECT_TRUE(Events::IsPhotoRowPublic(databaseHelper, *Secrets::MakeSecretsHelper(databaseHelper), transaction,
                                                 DbSchema::kEventGalleryPhotosTable, photo.id));
        }
        EXPECT_EQ(CountRows(transaction,
                            "SELECT COUNT(*) FROM event_gallery_photos WHERE consent_confirmed_by_person_id = "
                                + std::to_string(kReviewerPersonId)),
                  kSampleGalleryPhotoCount);
        // Stored as SVG, the way a real vector upload is.
        EXPECT_EQ(CountRows(transaction,
                            "SELECT COUNT(*) FROM source_photos s "
                            "JOIN photo_instances p ON p.photo_instance_id = s.photo_instance_id "
                            "WHERE p.type = 'svg'"),
                  kSamplePhotoCount + kSampleGalleryPhotoCount);

        // A Board Game Night date shows its series' photo.
        std::optional<Events::EventDetail> boardGames =
            events.GetEventDetail(transaction, SampleEventId(transaction, "board-game-night-1"));
        ASSERT_TRUE(boardGames.has_value());
        ASSERT_TRUE(boardGames->event.photo.has_value());
        EXPECT_EQ(boardGames->event.photo->table, DbSchema::kSeriesTable);

        // The video passed the columns' CHECK and reads back as YouTube's.
        std::optional<Events::EventDetail> concert =
            events.GetEventDetail(transaction, SampleEventId(transaction, "chorus-fall-concert"));
        ASSERT_TRUE(concert.has_value());
        ASSERT_TRUE(concert->event.video.has_value());
        EXPECT_EQ(concert->event.video->provider, Events::kVideoProviderYoutube);
        EXPECT_EQ(concert->event.video->id, "lVhJ_A8XUgc");
        std::optional<Events::SeriesDetail> bears = events.GetSeriesDetail(transaction, "bear-happy-hour");
        ASSERT_TRUE(bears.has_value());
        ASSERT_TRUE(bears->series.video.has_value());
        EXPECT_EQ(bears->series.video->id, "lVhJ_A8XUgc");
    });
}

TEST(PopulateSampleDataTest, ARerunLeavesThePhotosGalleryAndVideosAlone) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SampleMediaRerun", [&](Transaction& transaction) {
        Seed(transaction, testDb);
        PopulateSampleData(transaction, testDb.GetDatabaseHelper(), kReviewerPersonId);
        const int sourcePhotos = CountRows(transaction, "SELECT COUNT(*) FROM source_photos");

        SampleDataReport again = PopulateSampleData(transaction, testDb.GetDatabaseHelper(), kReviewerPersonId);

        EXPECT_EQ(again.photosAdded, 0);
        EXPECT_EQ(again.galleryPhotosAdded, 0);
        EXPECT_EQ(again.videosAdded, 0);
        // Each photo, the gallery, and each video.
        EXPECT_EQ(again.mediaAlreadyThere, kSamplePhotoCount + 1 + kSampleVideoCount);
        EXPECT_EQ(CountRows(transaction, "SELECT COUNT(*) FROM event_gallery_photos"),
                  kSampleGalleryPhotoCount);
        EXPECT_EQ(CountRows(transaction, "SELECT COUNT(*) FROM source_photos"), sourcePhotos);
    });
}

TEST(PopulateSampleDataTest, WithNoAdministratorTheGalleryIsSkippedAndSaysSo) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SampleMediaNoReviewer", [&](Transaction& transaction) {
        Seed(transaction, testDb);

        SampleDataReport report = PopulateSampleData(transaction, testDb.GetDatabaseHelper(), 0);

        EXPECT_TRUE(report.gallerySkippedNoReviewer);
        EXPECT_EQ(report.galleryPhotosAdded, 0);
        EXPECT_EQ(CountRows(transaction, "SELECT COUNT(*) FROM event_gallery_photos"), 0);
        // The rest needs no one's consent.
        EXPECT_EQ(report.photosAdded, kSamplePhotoCount);
        EXPECT_EQ(report.videosAdded, kSampleVideoCount);
    });
}

TEST(PopulateSampleDataTest, TheReviewerIsTheFirstAdministratorOrNobody) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("FirstAdministrator", [&](Transaction& transaction) {
        Seed(transaction, testDb);
        EXPECT_EQ(FirstAdministratorPersonId(transaction), 0);

        // Someone who isn't an administrator, then two who are.
        testDb.AddPerson(transaction, "member@example.com", "A", "Member", "hash");
        const int64_t first = testDb.AddPerson(transaction, "first@example.com", "First", "Admin", "hash");
        const int64_t second = testDb.AddPerson(transaction, "second@example.com", "Second", "Admin", "hash");
        AppSeedTest::AssignSeededRole(transaction, testDb, second, DbSchema::kRoleNameAdmin);
        AppSeedTest::AssignSeededRole(transaction, testDb, first, DbSchema::kRoleNameAdmin);
        EXPECT_EQ(FirstAdministratorPersonId(transaction), first);
    });
}

TEST(PopulateSampleDataTest, TheReportSaysWhatWasAddedAndWhatWasLeftOut) {
    SampleDataReport report;
    report.listingsCreated = 39;
    report.eventsCreated = 28;
    report.eventsApproved = 27;
    report.photosAdded = 5;
    report.galleryPhotosAdded = 3;
    report.videosAdded = 2;
    std::ostringstream complete;
    PrintSampleDataReport(report, complete);
    EXPECT_EQ(complete.str(),
              "Sample data: 39 listings created, 0 already there.\n"
              "Sample events: 28 created, 0 moved or updated, 0 unchanged; 27 approved.\n"
              "Sample media: 5 photos, 3 gallery photos and 2 videos added; 0 already there.\n");

    report.gallerySkippedNoReviewer = true;
    report.missingVocabulary = { "scene tag bear" };
    std::ostringstream partial;
    PrintSampleDataReport(report, partial);
    EXPECT_NE(partial.str().find("the sample gallery was left out"), std::string::npos);
    EXPECT_NE(partial.str().find("Not in this database, so left off: scene tag bear;"),
              std::string::npos);
}

// EV7: one 18+ event, two weeks out at the 18+ venue, whose regular bar night
// says it isn't.
TEST(PopulateSampleDataTest, OnlyRopeBasicsIsAdult) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OnlyRopeBasicsIsAdult", [&](Transaction& transaction) {
        Seed(transaction, testDb);
        PopulateSampleData(transaction, testDb.GetDatabaseHelper(), kReviewerPersonId);
        EXPECT_EQ(CountRows(transaction, "SELECT COUNT(*) FROM events WHERE adult"), 1);
        EXPECT_EQ(CountRows(transaction, "SELECT COUNT(*) FROM series WHERE adult"), 0);

        const int64_t nowUs = NowUs(transaction);
        const std::optional<Events::EventDetail> rope =
            Events::EventHelper(testDb.GetDatabaseHelper(), 365, true)
                .GetEventDetail(transaction, SampleEventId(transaction, "rope-basics-workshop"),
                                Events::AdultVisibility::kGate);
        ASSERT_TRUE(rope.has_value());
        EXPECT_EQ(rope->event.title, "Rope Basics Workshop");
        EXPECT_EQ(rope->event.venueName, "Iron & Oak");
        EXPECT_TRUE(rope->gated);
        EXPECT_GT(rope->event.startsAtUs, nowUs + 13 * Events::kUsPerDay);
        EXPECT_LT(rope->event.startsAtUs, nowUs + 15 * Events::kUsPerDay);
    });
}
