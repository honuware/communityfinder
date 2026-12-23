#include "business_logic/events/event_helper.h"

#include <functional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "db_schema/categories.h"
#include "db_schema/event_gallery_photos.h"
#include "db_schema/event_sources.h"
#include "db_schema/events.h"
#include "db_schema/freshness.h"
#include "db_schema/neighborhoods.h"
#include "db_schema/scene_tags.h"
#include "db_schema/series.h"
#include "db_schema/venue_profiles.h"
#include "db_schema/venues.h"
#include "sql_util/table_helpers/photo_test_support.h"
#include "test/src/util/database_test_helper.h"
#include "sql_util/table_helpers/venue_profiles.h"
#include "util/types.h"

namespace Events {
namespace {

constexpr int64_t kReviewerPersonId = 77;
constexpr int64_t kUsPerHour = 3'600LL * 1'000'000LL;

// The places, vocabulary and sources the tests share — built at the top of each
// test (no fixtures). The series T4T carries category `dance` and scene `trans`,
// which its instances inherit.
struct World {
    int64_t theCuff = 0;       // venue in capitol-hill
    int64_t sunsetTavern = 0;  // venue in ballard
    int64_t feed = 0;          // an ICS feed with no venue of its own
    int64_t cuffSite = 0;      // The Cuff's own site: its events happen there
    int64_t t4t = 0;           // series
};

World MakeWorld(Transaction& transaction, DatabaseHelper databaseHelper) {
    World world;
    TableHelpers::Neighborhoods neighborhoods(databaseHelper);
    auto addNeighborhood = [&](std::string_view slug) {
        return neighborhoods.AddNeighborhood(transaction, {
            { std::string(DbSchema::kNeighborhoodsSlug), std::string(slug) },
            { std::string(DbSchema::kNeighborhoodsDisplayName), std::string(slug) },
            { std::string(DbSchema::kNeighborhoodsRegion),
              std::string(DbSchema::kNeighborhoodsRegionSeattleCore) },
        });
    };
    int64_t capitolHill = addNeighborhood("capitol-hill");
    int64_t ballard = addNeighborhood("ballard");

    TableHelpers::Venues venues(databaseHelper);
    world.theCuff = venues.AddVenue(transaction, {
        { std::string(DbSchema::kVenuesName), "The Cuff" },
        { std::string(DbSchema::kVenuesAddress), "1533 13th Ave" },
        { std::string(DbSchema::kVenuesCity), "Seattle" },
        { std::string(DbSchema::kVenuesState), "WA" },
        { std::string(DbSchema::kVenuesZip), "98122" },
        { std::string(DbSchema::kVenuesNeighborhoodId), StringFromInt(capitolHill) },
    });
    world.sunsetTavern = venues.AddVenue(transaction, {
        { std::string(DbSchema::kVenuesName), "Sunset Tavern" },
        { std::string(DbSchema::kVenuesNeighborhoodId), StringFromInt(ballard) },
    });

    TableHelpers::Categories categories(databaseHelper);
    auto addCategory = [&](std::string_view slug, int64_t sortOrder, bool enabled) {
        return categories.AddCategory(transaction, {
            { std::string(DbSchema::kCategoriesSlug), std::string(slug) },
            { std::string(DbSchema::kCategoriesDisplayName), std::string(slug) },
            { std::string(DbSchema::kCategoriesSortOrder), StringFromInt(sortOrder) },
            { std::string(DbSchema::kCategoriesEnabled), enabled ? "true" : "false" },
        });
    };
    int64_t dance = addCategory("dance", 10, true);
    addCategory("drag", 20, true);
    addCategory("bar", 30, true);
    addCategory("retired", 40, false);

    TableHelpers::SceneTags sceneTags(databaseHelper);
    auto addSceneTag = [&](std::string_view slug, int64_t sortOrder) {
        return sceneTags.AddSceneTag(transaction, {
            { std::string(DbSchema::kSceneTagsSlug), std::string(slug) },
            { std::string(DbSchema::kSceneTagsDisplayName), std::string(slug) },
            { std::string(DbSchema::kSceneTagsSortOrder), StringFromInt(sortOrder) },
        });
    };
    int64_t trans = addSceneTag("trans", 10);
    addSceneTag("bears", 20);

    TableHelpers::EventSources sources(databaseHelper);
    world.feed = sources.AddSource(transaction, {
        { std::string(DbSchema::kEventSourcesName), "Community calendar" },
        { std::string(DbSchema::kEventSourcesKind), std::string(DbSchema::kEventSourcesKindIcsFeed) },
    });
    world.cuffSite = sources.AddSource(transaction, {
        { std::string(DbSchema::kEventSourcesName), "The Cuff site" },
        { std::string(DbSchema::kEventSourcesKind),
          std::string(DbSchema::kEventSourcesKindVenueSite) },
        { std::string(DbSchema::kEventSourcesVenueId), StringFromInt(world.theCuff) },
    });

    TableHelpers::Series series(databaseHelper);
    world.t4t = series.AddSeries(transaction, {
        { std::string(DbSchema::kSeriesTitle), "T4T" },
        { std::string(DbSchema::kSeriesSlug), "t4t" },
    });
    TableHelpers::SeriesCategoryAssignments(databaseHelper).Assign(transaction, world.t4t, dance);
    TableHelpers::SeriesSceneTagAssignments(databaseHelper).Assign(transaction, world.t4t, trans);
    return world;
}

int64_t NowUs(Transaction& transaction) {
    return std::stoll(transaction.RunSqlStatementReturningOneValue("SELECT now_us()"));
}

IngestItem Item(int64_t sourceId, std::string_view externalKey, int64_t startsAtUs) {
    IngestItem item;
    item.sourceId = sourceId;
    item.externalKey = std::string(externalKey);
    item.title = "Event " + std::string(externalKey);
    item.startsAtUs = startsAtUs;
    return item;
}

IngestItemResult IngestOne(Transaction& transaction, EventHelper& helper, const IngestItem& item) {
    IngestResult result = helper.IngestEvents(transaction, { item });
    EXPECT_TRUE(result.ok) << result.errorCode;
    return result.ok && result.items.size() == 1 ? result.items[0] : IngestItemResult();
}

void Approve(Transaction& transaction, EventHelper& helper, int64_t eventId) {
    ReviewResult review =
        helper.ReviewEvent(transaction, eventId, ReviewAction::Approve, kReviewerPersonId, "ok");
    EXPECT_TRUE(review.ok) << review.errorCode;
}

std::string ColumnOf(const KeyValueTable& row, std::string_view column) {
    return row.at(std::string(column));
}

std::vector<std::string> OwnCategorySlugs(Transaction& transaction, DatabaseHelper databaseHelper,
                                          int64_t eventId) {
    std::vector<std::string> slugs;
    for (const KeyValueTable& row : TableHelpers::EventCategoryAssignments(databaseHelper)
                                        .GetForEvent(transaction, eventId)) {
        slugs.push_back(row.at(std::string(TableHelpers::kEventCategoryAssignmentsCategorySlug)));
    }
    return slugs;
}

std::vector<int64_t> IdsOf(const std::vector<PublicEvent>& events) {
    std::vector<int64_t> ids;
    for (const PublicEvent& event : events) {
        ids.push_back(event.id);
    }
    return ids;
}

std::vector<int64_t> IdsOf(const UpcomingEvents& upcoming) {
    return IdsOf(upcoming.events);
}

const PublicEvent* FindEvent(const std::vector<PublicEvent>& events, int64_t id) {
    for (const PublicEvent& event : events) {
        if (event.id == id) return &event;
    }
    return nullptr;
}

// ---- The clamp (no database) ----

constexpr int64_t kNow = 1'800'000'000'000'000LL;
// The smallest past-events window, which leaves only the one-day slack.
constexpr int64_t kOneDayWindow = 1;

TEST(ClampUpcomingWindowTest, DefaultsToNowPlusTheDefaultWindow) {
    UpcomingWindow window = ClampUpcomingWindow(kNow, 0, 0, kOneDayWindow);
    EXPECT_EQ(window.fromUs, kNow);
    EXPECT_EQ(window.toUs, kNow + kUpcomingDefaultWindowDays * kUsPerDay);
    // A longer past-events window doesn't move the default.
    window = ClampUpcomingWindow(kNow, 0, 0, 365);
    EXPECT_EQ(window.fromUs, kNow);
}

TEST(ClampUpcomingWindowTest, CapsAtTheMaxWindow) {
    UpcomingWindow window = ClampUpcomingWindow(kNow, kNow, kNow + 200 * kUsPerDay, kOneDayWindow);
    EXPECT_EQ(window.toUs, kNow + kUpcomingMaxWindowDays * kUsPerDay);

    // Inside the cap, an explicit end is kept as asked.
    window = ClampUpcomingWindow(kNow, kNow, kNow + 10 * kUsPerDay, kOneDayWindow);
    EXPECT_EQ(window.toUs, kNow + 10 * kUsPerDay);
}

TEST(ClampUpcomingWindowTest, FromReachesBackOneDayAtLeast) {
    UpcomingWindow window = ClampUpcomingWindow(kNow, kNow - 10 * kUsPerDay, 0, kOneDayWindow);
    EXPECT_EQ(window.fromUs, kNow - kUpcomingLookBackDays * kUsPerDay);
    EXPECT_EQ(window.toUs, window.fromUs + kUpcomingDefaultWindowDays * kUsPerDay);

    // Within the slack (an evening already under way), kept.
    window = ClampUpcomingWindow(kNow, kNow - 3 * kUsPerHour, 0, kOneDayWindow);
    EXPECT_EQ(window.fromUs, kNow - 3 * kUsPerHour);
}

// EV4 §10: the calendar's past months. `from` reaches back as far as the
// past-events window, and no further.
TEST(ClampUpcomingWindowTest, FromReachesBackToThePastEventsWindow) {
    UpcomingWindow window = ClampUpcomingWindow(kNow, kNow - 10 * kUsPerDay, 0, 30);
    EXPECT_EQ(window.fromUs, kNow - 10 * kUsPerDay);
    window = ClampUpcomingWindow(kNow, kNow - 400 * kUsPerDay, 0, 30);
    EXPECT_EQ(window.fromUs, kNow - 30 * kUsPerDay);
    // The cap still counts from `from`.
    window = ClampUpcomingWindow(kNow, kNow - 30 * kUsPerDay, kNow + 200 * kUsPerDay, 30);
    EXPECT_EQ(window.toUs, kNow - 30 * kUsPerDay + kUpcomingMaxWindowDays * kUsPerDay);
}

TEST(ClampUpcomingWindowTest, BackwardsRequestIsAnEmptyWindow) {
    UpcomingWindow window =
        ClampUpcomingWindow(kNow, kNow + 5 * kUsPerDay, kNow + 2 * kUsPerDay, kOneDayWindow);
    EXPECT_EQ(window.toUs, window.fromUs);
}

// ---- The past-events rule (no database) ----

TEST(PastEventRuleTest, AnEventEndsAtItsEndOrTwoHoursAfterItsStart) {
    EXPECT_EQ(EventEndUs(kNow, kNow + 5 * kUsPerHour), kNow + 5 * kUsPerHour);
    EXPECT_EQ(EventEndUs(kNow, std::nullopt), kNow + 2 * kUsPerHour);
}

TEST(PastEventRuleTest, PublicUntilTheWindowPassesItsEnd) {
    const int64_t cutoffUs = PastEventCutoffUs(kNow, 30);
    EXPECT_EQ(cutoffUs, kNow - 30 * kUsPerDay);
    const std::string_view archived = DbSchema::kEventsStatusArchived;
    // Ending exactly at the cutoff is still inside.
    EXPECT_TRUE(IsPublicEvent(archived, cutoffUs - kUsPerHour, cutoffUs, kNow, 30));
    EXPECT_FALSE(IsPublicEvent(archived, cutoffUs - kUsPerHour, cutoffUs - 1, kNow, 30));
    // Without an end, two hours after the start.
    EXPECT_TRUE(IsPublicEvent(archived, cutoffUs - 2 * kUsPerHour, std::nullopt, kNow, 30));
    EXPECT_FALSE(IsPublicEvent(archived, cutoffUs - 2 * kUsPerHour - 1, std::nullopt, kNow, 30));
    // An approved one the sweep hasn't reached follows the same rule.
    EXPECT_FALSE(IsPublicEvent(DbSchema::kEventsStatusApproved, cutoffUs - kUsPerDay,
                               std::nullopt, kNow, 30));
    EXPECT_TRUE(IsPublicEvent(DbSchema::kEventsStatusApproved, kNow + kUsPerDay,
                              std::nullopt, kNow, 30));
    // The status rule still comes first.
    EXPECT_FALSE(IsPublicEvent(DbSchema::kEventsStatusPending, kNow + kUsPerDay,
                               std::nullopt, kNow, 30));
    EXPECT_FALSE(IsPublicEvent(DbSchema::kEventsStatusRejected, kNow + kUsPerDay,
                               std::nullopt, kNow, 30));
}

// ---- The venue address line (no database) ----

TEST(FormatVenueAddressTest, JoinsThePartsItHas) {
    EXPECT_EQ(FormatVenueAddress("1533 13th Ave", "Seattle", "WA", "98122"),
              "1533 13th Ave, Seattle, WA 98122");
    EXPECT_EQ(FormatVenueAddress("1533 13th Ave", "", "", ""), "1533 13th Ave");
    EXPECT_EQ(FormatVenueAddress("", "Seattle", "WA", ""), "Seattle, WA");
    EXPECT_EQ(FormatVenueAddress("1533 13th Ave", "Seattle", "", "98122"),
              "1533 13th Ave, Seattle, 98122");
    EXPECT_EQ(FormatVenueAddress("", "", "", ""), "");
}

// ---- Ingest ----

TEST(EventHelperTest, IngestCreatesPendingScannedEvents) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("IngestCreatesPendingScannedEvents", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        int64_t startsAtUs = NowUs(transaction) + kUsPerDay;

        IngestItem atTheCuff = Item(world.cuffSite, "cuff-1", startsAtUs);
        atTheCuff.endsAtUs = startsAtUs + 3 * kUsPerHour;
        atTheCuff.description = "Second Saturdays.";
        atTheCuff.costText = "$10";
        atTheCuff.seriesSlug = "t4t";
        atTheCuff.categorySlugs = std::vector<std::string>{ "drag" };
        IngestItem fromTheFeed = Item(world.feed, "feed-1", startsAtUs);
        IngestItem elsewhere = Item(world.cuffSite, "cuff-2", startsAtUs);
        elsewhere.venueId = world.sunsetTavern;

        IngestResult result =
            helper.IngestEvents(transaction, { atTheCuff, fromTheFeed, elsewhere });
        ASSERT_TRUE(result.ok) << result.errorCode;
        ASSERT_EQ(result.items.size(), 3u);
        for (const IngestItemResult& item : result.items) {
            EXPECT_EQ(item.outcome, kIngestOutcomeCreated);
            EXPECT_GT(item.eventId, 0);
        }

        TableHelpers::Events events(databaseHelper);
        KeyValueTable row = events.GetEvent(transaction, result.items[0].eventId);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsStatus), DbSchema::kEventsStatusPending);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsOrigin), DbSchema::kEventsOriginScanned);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsSourceId), StringFromInt(world.cuffSite));
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsExternalKey), "cuff-1");
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsEndsAtUs),
                  StringFromInt(startsAtUs + 3 * kUsPerHour));
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsDescription), "Second Saturdays.");
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsCostText), "$10");
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsSeriesId), StringFromInt(world.t4t));
        // No venue stated: a venue_site source's events happen at its venue.
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsVenueId), StringFromInt(world.theCuff));
        EXPECT_EQ(OwnCategorySlugs(transaction, databaseHelper, result.items[0].eventId),
                  std::vector<std::string>{ "drag" });

        // A feed with no venue of its own leaves the venue empty…
        row = events.GetEvent(transaction, result.items[1].eventId);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsVenueId), "");
        // …and a stated venue beats the source's.
        row = events.GetEvent(transaction, result.items[2].eventId);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsVenueId), StringFromInt(world.sunsetTavern));
    });
}

TEST(EventHelperTest, ReingestingAnIdenticalBatchIsAllUnchanged) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ReingestingAnIdenticalBatchIsAllUnchanged", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        int64_t startsAtUs = NowUs(transaction) + kUsPerDay;

        IngestItem first = Item(world.cuffSite, "cuff-1", startsAtUs);
        first.endsAtUs = startsAtUs + kUsPerHour;
        first.description = "Bring a friend.";
        first.seriesSlug = "t4t";
        first.categorySlugs = std::vector<std::string>{ "drag", "bar" };
        first.sceneTagSlugs = std::vector<std::string>{ "bears" };
        IngestItem second = Item(world.feed, "feed-1", startsAtUs);
        second.venueId = world.sunsetTavern;
        std::vector<IngestItem> batch = { first, second };

        IngestResult created = helper.IngestEvents(transaction, batch);
        ASSERT_TRUE(created.ok) << created.errorCode;
        Approve(transaction, helper, created.items[0].eventId);

        IngestResult again = helper.IngestEvents(transaction, batch);
        ASSERT_TRUE(again.ok) << again.errorCode;
        ASSERT_EQ(again.items.size(), 2u);
        for (size_t index = 0; index < again.items.size(); ++index) {
            EXPECT_EQ(again.items[index].outcome, kIngestOutcomeUnchanged);
            EXPECT_EQ(again.items[index].eventId, created.items[index].eventId);
        }
        KeyValueTable row =
            TableHelpers::Events(databaseHelper).GetEvent(transaction, created.items[0].eventId);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsStatus), DbSchema::kEventsStatusApproved);
    });
}

TEST(EventHelperTest, MinorChangeUpdatesSilently) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("MinorChangeUpdatesSilently", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        IngestItem item = Item(world.cuffSite, "cuff-1", NowUs(transaction) + kUsPerDay);
        item.categorySlugs = std::vector<std::string>{ "drag" };
        int64_t eventId = IngestOne(transaction, helper, item).eventId;
        Approve(transaction, helper, eventId);

        item.title = "Retitled";
        item.costText = "Free before 10";
        item.categorySlugs = std::vector<std::string>{ "bar" };
        EXPECT_EQ(IngestOne(transaction, helper, item).outcome, kIngestOutcomeUpdated);

        KeyValueTable row = TableHelpers::Events(databaseHelper).GetEvent(transaction, eventId);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsStatus), DbSchema::kEventsStatusApproved);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsTitle), "Retitled");
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsCostText), "Free before 10");
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsReviewNotes), "ok");
        EXPECT_EQ(OwnCategorySlugs(transaction, databaseHelper, eventId),
                  std::vector<std::string>{ "bar" });
    });
}

TEST(EventHelperTest, DateChangeOnAnApprovedEventRevertsToPending) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DateChangeOnAnApprovedEventRevertsToPending", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        IngestItem item = Item(world.feed, "feed-1", NowUs(transaction) + kUsPerDay);
        int64_t eventId = IngestOne(transaction, helper, item).eventId;
        Approve(transaction, helper, eventId);

        item.startsAtUs += kUsPerHour;
        EXPECT_EQ(IngestOne(transaction, helper, item).outcome, kIngestOutcomeRevertedToPending);

        KeyValueTable row = TableHelpers::Events(databaseHelper).GetEvent(transaction, eventId);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsStatus), DbSchema::kEventsStatusPending);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsStartsAtUs), StringFromInt(item.startsAtUs));
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsReviewNotes), kReviewNoteChangedByRescan);
        // Who approved it last stays on record.
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsReviewedByPersonId),
                  StringFromInt(kReviewerPersonId));
    });
}

TEST(EventHelperTest, VenueChangeOnAnApprovedEventRevertsToPending) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("VenueChangeOnAnApprovedEventRevertsToPending", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        IngestItem item = Item(world.feed, "feed-1", NowUs(transaction) + kUsPerDay);
        item.venueId = world.theCuff;
        int64_t eventId = IngestOne(transaction, helper, item).eventId;
        Approve(transaction, helper, eventId);

        item.venueId = world.sunsetTavern;
        EXPECT_EQ(IngestOne(transaction, helper, item).outcome, kIngestOutcomeRevertedToPending);
        KeyValueTable row = TableHelpers::Events(databaseHelper).GetEvent(transaction, eventId);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsStatus), DbSchema::kEventsStatusPending);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsVenueId), StringFromInt(world.sunsetTavern));
    });
}

TEST(EventHelperTest, MajorChangeOnAPendingEventJustUpdates) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("MajorChangeOnAPendingEventJustUpdates", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        IngestItem item = Item(world.feed, "feed-1", NowUs(transaction) + kUsPerDay);
        int64_t eventId = IngestOne(transaction, helper, item).eventId;

        item.startsAtUs += kUsPerHour;
        EXPECT_EQ(IngestOne(transaction, helper, item).outcome, kIngestOutcomeUpdated);
        KeyValueTable row = TableHelpers::Events(databaseHelper).GetEvent(transaction, eventId);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsStatus), DbSchema::kEventsStatusPending);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsReviewNotes), "");
    });
}

TEST(EventHelperTest, RejectedAndArchivedEventsAreNeverTouched) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("RejectedAndArchivedEventsAreNeverTouched", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        TableHelpers::Events events(databaseHelper);
        int64_t startsAtUs = NowUs(transaction) + kUsPerDay;
        IngestItem rejectedItem = Item(world.feed, "feed-1", startsAtUs);
        IngestItem archivedItem = Item(world.feed, "feed-2", startsAtUs);
        int64_t rejectedId = IngestOne(transaction, helper, rejectedItem).eventId;
        int64_t archivedId = IngestOne(transaction, helper, archivedItem).eventId;
        ASSERT_TRUE(helper.ReviewEvent(transaction, rejectedId, ReviewAction::Reject,
                                       kReviewerPersonId, "spam").ok);
        events.UpdateEvent(transaction, archivedId, {
            { std::string(DbSchema::kEventsStatus), std::string(DbSchema::kEventsStatusArchived) },
        });

        rejectedItem.startsAtUs += kUsPerHour;
        rejectedItem.title = "Try again";
        archivedItem.startsAtUs += kUsPerHour;
        IngestResult result = helper.IngestEvents(transaction, { rejectedItem, archivedItem });
        ASSERT_TRUE(result.ok) << result.errorCode;
        EXPECT_EQ(result.items[0].outcome, kIngestOutcomeRejectedKept);
        EXPECT_EQ(result.items[0].eventId, rejectedId);
        EXPECT_EQ(result.items[1].outcome, kIngestOutcomeArchivedKept);

        KeyValueTable rejected = events.GetEvent(transaction, rejectedId);
        EXPECT_EQ(ColumnOf(rejected, DbSchema::kEventsStatus), DbSchema::kEventsStatusRejected);
        EXPECT_EQ(ColumnOf(rejected, DbSchema::kEventsTitle), "Event feed-1");
        EXPECT_EQ(ColumnOf(rejected, DbSchema::kEventsStartsAtUs), StringFromInt(startsAtUs));
        KeyValueTable archived = events.GetEvent(transaction, archivedId);
        EXPECT_EQ(ColumnOf(archived, DbSchema::kEventsStatus), DbSchema::kEventsStatusArchived);
        EXPECT_EQ(ColumnOf(archived, DbSchema::kEventsStartsAtUs), StringFromInt(startsAtUs));
    });
}

TEST(EventHelperTest, AbsentFieldsKeepWhatTheEventHas) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AbsentFieldsKeepWhatTheEventHas", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        TableHelpers::Events events(databaseHelper);
        IngestItem item = Item(world.feed, "feed-1", NowUs(transaction) + kUsPerDay);
        item.description = "Feed text";
        item.seriesSlug = "t4t";
        item.categorySlugs = std::vector<std::string>{ "drag" };
        int64_t eventId = IngestOne(transaction, helper, item).eventId;
        // A curator fixes the description by hand.
        events.UpdateEvent(transaction, eventId, {
            { std::string(DbSchema::kEventsDescription), "Curator text" },
        });

        // The next scan says nothing about description, series or categories.
        item.description.reset();
        item.seriesSlug.reset();
        item.categorySlugs.reset();
        EXPECT_EQ(IngestOne(transaction, helper, item).outcome, kIngestOutcomeUnchanged);

        KeyValueTable row = events.GetEvent(transaction, eventId);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsDescription), "Curator text");
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsSeriesId), StringFromInt(world.t4t));
        EXPECT_EQ(OwnCategorySlugs(transaction, databaseHelper, eventId),
                  std::vector<std::string>{ "drag" });
    });
}

TEST(EventHelperTest, StatedEmptyValuesClear) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("StatedEmptyValuesClear", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        IngestItem item = Item(world.feed, "feed-1", NowUs(transaction) + kUsPerDay);
        item.seriesSlug = "t4t";
        item.categorySlugs = std::vector<std::string>{ "drag", "bar" };
        int64_t eventId = IngestOne(transaction, helper, item).eventId;

        // An empty list clears the event's own set (so the series' applies
        // again); an empty series slug detaches it.
        item.categorySlugs = std::vector<std::string>{};
        item.seriesSlug = "";
        EXPECT_EQ(IngestOne(transaction, helper, item).outcome, kIngestOutcomeUpdated);

        KeyValueTable row = TableHelpers::Events(databaseHelper).GetEvent(transaction, eventId);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsSeriesId), "");
        EXPECT_TRUE(OwnCategorySlugs(transaction, databaseHelper, eventId).empty());
    });
}

TEST(EventHelperTest, UnknownAndDisabledSlugsAreIgnoredAndReported) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("UnknownAndDisabledSlugsAreIgnoredAndReported", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        IngestItem item = Item(world.feed, "feed-1", NowUs(transaction) + kUsPerDay);
        item.categorySlugs = std::vector<std::string>{ "drag", "no-such-category", "retired" };
        item.sceneTagSlugs = std::vector<std::string>{ "bears", "no-such-scene" };
        item.seriesSlug = "no-such-series";

        IngestItemResult result = IngestOne(transaction, helper, item);
        EXPECT_EQ(result.outcome, kIngestOutcomeCreated);
        EXPECT_EQ(result.ignoredCategorySlugs,
                  (std::vector<std::string>{ "no-such-category", "retired" }));
        EXPECT_EQ(result.ignoredSceneTagSlugs, std::vector<std::string>{ "no-such-scene" });
        EXPECT_EQ(result.ignoredSeriesSlug, "no-such-series");

        KeyValueTable row =
            TableHelpers::Events(databaseHelper).GetEvent(transaction, result.eventId);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsSeriesId), "");
        EXPECT_EQ(OwnCategorySlugs(transaction, databaseHelper, result.eventId),
                  std::vector<std::string>{ "drag" });
    });
}

TEST(EventHelperTest, OneBadItemFailsTheBatchBeforeAnyWrite) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OneBadItemFailsTheBatchBeforeAnyWrite", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        int64_t startsAtUs = NowUs(transaction) + kUsPerDay;
        IngestItem good = Item(world.feed, "feed-1", startsAtUs);
        IngestItem bad = Item(world.feed, "feed-2", startsAtUs);
        bad.title = "";

        IngestResult result = helper.IngestEvents(transaction, { good, bad });
        EXPECT_FALSE(result.ok);
        EXPECT_EQ(result.errorCode, kEventErrorMissingTitle);
        EXPECT_EQ(result.errorItemIndex, 1);
        EXPECT_TRUE(result.items.empty());
        EXPECT_TRUE(TableHelpers::Events(databaseHelper)
                        .GetEventBySourceAndExternalKey(transaction, world.feed, "feed-1")
                        .empty());
    });
}

TEST(EventHelperTest, IngestValidationErrorCodes) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("IngestValidationErrorCodes", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        const IngestItem valid = Item(world.feed, "feed-1", NowUs(transaction) + kUsPerDay);

        struct Case {
            std::function<void(IngestItem&)> breakIt;
            std::string_view errorCode;
        };
        const std::vector<Case> cases = {
            { [](IngestItem& item) { item.sourceId = 999999; }, kEventErrorSourceNotFound },
            { [](IngestItem& item) { item.sourceId = 0; }, kEventErrorSourceNotFound },
            { [](IngestItem& item) { item.externalKey = ""; }, kEventErrorMissingExternalKey },
            { [](IngestItem& item) { item.title = ""; }, kEventErrorMissingTitle },
            { [](IngestItem& item) { item.startsAtUs = 0; }, kEventErrorMissingStart },
            { [](IngestItem& item) { item.endsAtUs = item.startsAtUs - 1; },
              kEventErrorEndBeforeStart },
            { [](IngestItem& item) { item.venueId = 999999; }, kEventErrorVenueNotFound },
        };
        for (const Case& testCase : cases) {
            IngestItem item = valid;
            testCase.breakIt(item);
            IngestResult result = helper.IngestEvents(transaction, { item });
            EXPECT_FALSE(result.ok) << testCase.errorCode;
            EXPECT_EQ(result.errorCode, testCase.errorCode);
            EXPECT_EQ(result.errorItemIndex, 0);
        }
        // An end equal to the start is fine (a zero-length listing).
        IngestItem instant = valid;
        instant.endsAtUs = instant.startsAtUs;
        EXPECT_TRUE(helper.IngestEvents(transaction, { instant }).ok);
    });
}

// ---- Review ----

TEST(EventHelperTest, ReviewTransitions) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ReviewTransitions", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        int64_t nowUs = NowUs(transaction);
        int64_t eventId =
            IngestOne(transaction, helper, Item(world.feed, "feed-1", nowUs + kUsPerDay)).eventId;

        ReviewResult approved = helper.ReviewEvent(
            transaction, eventId, ReviewAction::Approve, kReviewerPersonId, "Looks right");
        EXPECT_TRUE(approved.ok);
        EXPECT_EQ(approved.status, DbSchema::kEventsStatusApproved);
        KeyValueTable row = TableHelpers::Events(databaseHelper).GetEvent(transaction, eventId);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsStatus), DbSchema::kEventsStatusApproved);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsReviewedByPersonId),
                  StringFromInt(kReviewerPersonId));
        // now_us() is the wall clock (clock_timestamp()), so the stamp is at or
        // after the time read at the top of the test, not equal to it.
        EXPECT_GE(std::stoll(ColumnOf(row, DbSchema::kEventsReviewedUs)), nowUs);
        EXPECT_EQ(ColumnOf(row, DbSchema::kEventsReviewNotes), "Looks right");

        // Re-applying the current status is a no-op the caller should hear about.
        ReviewResult again = helper.ReviewEvent(
            transaction, eventId, ReviewAction::Approve, kReviewerPersonId, "");
        EXPECT_FALSE(again.ok);
        EXPECT_EQ(again.errorCode, kEventErrorInvalidTransition);
        EXPECT_EQ(again.status, DbSchema::kEventsStatusApproved);

        // approved ↔ rejected are corrections.
        ReviewResult rejected = helper.ReviewEvent(
            transaction, eventId, ReviewAction::Reject, kReviewerPersonId, "Duplicate");
        EXPECT_TRUE(rejected.ok);
        EXPECT_EQ(rejected.status, DbSchema::kEventsStatusRejected);
        EXPECT_EQ(helper.ReviewEvent(transaction, eventId, ReviewAction::Reject,
                                     kReviewerPersonId, "").errorCode,
                  kEventErrorInvalidTransition);
        EXPECT_TRUE(helper.ReviewEvent(transaction, eventId, ReviewAction::Approve,
                                       kReviewerPersonId, "Not a duplicate").ok);

        // pending → rejected directly.
        int64_t otherId =
            IngestOne(transaction, helper, Item(world.feed, "feed-2", nowUs + kUsPerDay)).eventId;
        EXPECT_TRUE(helper.ReviewEvent(transaction, otherId, ReviewAction::Reject,
                                       kReviewerPersonId, "").ok);
    });
}

TEST(EventHelperTest, ReviewRefusesArchivedAndUnknownEvents) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ReviewRefusesArchivedAndUnknownEvents", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        int64_t eventId = IngestOne(
            transaction, helper, Item(world.feed, "feed-1", NowUs(transaction) + kUsPerDay)).eventId;
        TableHelpers::Events(databaseHelper).UpdateEvent(transaction, eventId, {
            { std::string(DbSchema::kEventsStatus), std::string(DbSchema::kEventsStatusArchived) },
        });

        for (ReviewAction action : { ReviewAction::Approve, ReviewAction::Reject }) {
            ReviewResult result =
                helper.ReviewEvent(transaction, eventId, action, kReviewerPersonId, "");
            EXPECT_FALSE(result.ok);
            EXPECT_EQ(result.errorCode, kEventErrorInvalidTransition);
            EXPECT_EQ(result.status, DbSchema::kEventsStatusArchived);
        }
        ReviewResult missing = helper.ReviewEvent(
            transaction, 999999, ReviewAction::Approve, kReviewerPersonId, "");
        EXPECT_FALSE(missing.ok);
        EXPECT_EQ(missing.errorCode, kEventErrorNotFound);
    });
}

// ---- The public list ----

TEST(EventHelperTest, PendingAndRejectedEventsAreNeverPublic) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("PendingAndRejectedEventsAreNeverPublic", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        int64_t startsAtUs = NowUs(transaction) + kUsPerDay;
        int64_t approved = IngestOne(transaction, helper, Item(world.feed, "approved", startsAtUs)).eventId;
        IngestOne(transaction, helper, Item(world.feed, "pending", startsAtUs));
        int64_t rejected = IngestOne(transaction, helper, Item(world.feed, "rejected", startsAtUs)).eventId;
        Approve(transaction, helper, approved);
        helper.ReviewEvent(transaction, rejected, ReviewAction::Reject, kReviewerPersonId, "");

        EXPECT_EQ(IdsOf(helper.GetUpcomingPublic(transaction, UpcomingQuery())),
                  std::vector<int64_t>{ approved });
        EXPECT_TRUE(IsPublicEventStatus(DbSchema::kEventsStatusApproved));
        EXPECT_TRUE(IsPublicEventStatus(DbSchema::kEventsStatusArchived));
        EXPECT_FALSE(IsPublicEventStatus(DbSchema::kEventsStatusPending));
        EXPECT_FALSE(IsPublicEventStatus(DbSchema::kEventsStatusRejected));
    });
}

// EV4 OQ3: archived means "past and settled," not hidden. A past-dated window
// still shows it, its detail still loads, but the default window, which starts
// at now, has moved past it.
TEST(EventHelperTest, ArchivedEventsStayReadableButLeaveTheUpcomingList) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ArchivedEventsStayReadable", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        const int64_t nowUs = NowUs(transaction);
        int64_t lastNight = IngestOne(
            transaction, helper, Item(world.feed, "last-night", nowUs - 20 * kUsPerHour)).eventId;
        int64_t pendingLastNight = IngestOne(
            transaction, helper, Item(world.feed, "pending-last-night", nowUs - 19 * kUsPerHour)).eventId;
        Approve(transaction, helper, lastNight);
        TableHelpers::Events(databaseHelper).UpdateEvent(transaction, lastNight, {
            { std::string(DbSchema::kEventsStatus), std::string(DbSchema::kEventsStatusArchived) },
        });

        UpcomingQuery sinceYesterday;
        sinceYesterday.fromUs = nowUs - kUsPerDay;
        EXPECT_EQ(IdsOf(helper.GetUpcomingPublic(transaction, sinceYesterday)),
                  std::vector<int64_t>{ lastNight });
        EXPECT_TRUE(helper.GetUpcomingPublic(transaction, UpcomingQuery()).events.empty());

        std::optional<EventDetail> detail = helper.GetEventDetail(transaction, lastNight);
        ASSERT_TRUE(detail.has_value());
        EXPECT_EQ(detail->status, DbSchema::kEventsStatusArchived);
        EXPECT_TRUE(IsPublicEventStatus(detail->status));
        EXPECT_TRUE(detail->isPublic);
        EXPECT_FALSE(IsPublicEventStatus(helper.GetEventDetail(transaction, pendingLastNight)->status));
        EXPECT_FALSE(helper.GetEventDetail(transaction, pendingLastNight)->isPublic);
    });
}

// EV4 §10 (OQ8): past the window, an event is hidden from every public read —
// the calendar range, the past list and its page — but not deleted.
TEST(EventHelperTest, ThePastEventsWindowHidesOlderEvents) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ThePastEventsWindowHidesOlderEvents", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper, 30);
        const int64_t nowUs = NowUs(transaction);
        auto addApproved = [&](std::string_view key, int64_t startsAtUs) {
            int64_t id = IngestOne(transaction, helper, Item(world.feed, key, startsAtUs)).eventId;
            Approve(transaction, helper, id);
            return id;
        };
        auto addArchived = [&](std::string_view key, int64_t startsAtUs) {
            int64_t id = addApproved(key, startsAtUs);
            TableHelpers::Events(databaseHelper).UpdateEvent(transaction, id, {
                { std::string(DbSchema::kEventsStatus), std::string(DbSchema::kEventsStatusArchived) },
            });
            return id;
        };
        int64_t inside = addArchived("inside", nowUs - 29 * kUsPerDay);
        int64_t outside = addArchived("outside", nowUs - 31 * kUsPerDay);
        // An approved one the sweep hasn't reached is held to the same window.
        int64_t unswept = addApproved("unswept", nowUs - 31 * kUsPerDay);

        UpcomingQuery lastTwoMonths;
        lastTwoMonths.fromUs = nowUs - 60 * kUsPerDay;
        lastTwoMonths.toUs = nowUs;
        EXPECT_EQ(IdsOf(helper.GetUpcomingPublic(transaction, lastTwoMonths)),
                  std::vector<int64_t>{ inside });
        EXPECT_EQ(IdsOf(helper.GetPastPublic(transaction, PastQuery()).events),
                  std::vector<int64_t>{ inside });
        EXPECT_TRUE(helper.GetEventDetail(transaction, inside)->isPublic);
        EXPECT_FALSE(helper.GetEventDetail(transaction, outside)->isPublic);
        EXPECT_FALSE(helper.GetEventDetail(transaction, unswept)->isPublic);

        // Hidden, not deleted: a longer window shows it again.
        EventHelper longer(databaseHelper, 60);
        EXPECT_TRUE(longer.GetEventDetail(transaction, outside)->isPublic);
        EXPECT_EQ(longer.GetPastPublic(transaction, PastQuery()).events.size(), 3u);
    });
}

// Paging counts matching events, newest first, even when the matches run past
// one batch of candidates.
TEST(EventHelperTest, PastEventsPageByMatchesAcrossBatches) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("PastEventsPageByMatchesAcrossBatches", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        TableHelpers::Events events(databaseHelper);
        const int64_t nowUs = NowUs(transaction);
        // Hourly into the past; every tenth at The Cuff (capitol-hill). The
        // newest started an hour ago and is still going.
        std::vector<int64_t> atTheCuff;
        for (int index = 0; index < 105; ++index) {
            const bool cuff = index % 10 == 0;
            int64_t id = events.AddEvent(transaction, {
                { std::string(DbSchema::kEventsTitle), "Past " + StringFromInt(index) },
                { std::string(DbSchema::kEventsStartsAtUs), StringFromInt(nowUs - (index + 1) * kUsPerHour) },
                { std::string(DbSchema::kEventsStatus), std::string(DbSchema::kEventsStatusArchived) },
                { std::string(DbSchema::kEventsVenueId),
                  StringFromInt(cuff ? world.theCuff : world.sunsetTavern) },
            });
            if (cuff) atTheCuff.push_back(id);
        }
        ASSERT_EQ(atTheCuff.size(), 11u);

        PastQuery query;
        query.neighborhoodSlug = "capitol-hill";
        query.limit = 5;
        PastEvents first = helper.GetPastPublic(transaction, query);
        EXPECT_EQ(IdsOf(first.events), std::vector<int64_t>(atTheCuff.begin(), atTheCuff.begin() + 5));
        EXPECT_TRUE(first.hasMore);
        query.offset = 5;
        PastEvents second = helper.GetPastPublic(transaction, query);
        EXPECT_EQ(IdsOf(second.events), std::vector<int64_t>(atTheCuff.begin() + 5, atTheCuff.begin() + 10));
        EXPECT_TRUE(second.hasMore);
        query.offset = 10;
        PastEvents third = helper.GetPastPublic(transaction, query);
        EXPECT_EQ(IdsOf(third.events), std::vector<int64_t>{ atTheCuff[10] });
        EXPECT_FALSE(third.hasMore);

        // Without those filters, the page starts at the offset.
        PastQuery plain;
        plain.offset = 100;
        plain.limit = 50;
        PastEvents tail = helper.GetPastPublic(transaction, plain);
        EXPECT_EQ(tail.events.size(), 5u);
        EXPECT_FALSE(tail.hasMore);
        // The page size is clamped, and a bad one is the default.
        plain.offset = 0;
        plain.limit = 1000;
        EXPECT_EQ(helper.GetPastPublic(transaction, plain).events.size(),
                  static_cast<size_t>(kPastEventsMaxPageSize));
        plain.limit = 0;
        EXPECT_EQ(helper.GetPastPublic(transaction, plain).events.size(),
                  static_cast<size_t>(kPastEventsDefaultPageSize));
    });
}

TEST(EventHelperTest, TheWindowDefaultsTo42DaysAndCapsAt92) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheWindowDefaultsTo42DaysAndCapsAt92", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        // The smallest past-events window, so `from` reaches back one day.
        EventHelper helper(databaseHelper, kOneDayWindow);
        int64_t nowUs = NowUs(transaction);
        auto addApproved = [&](std::string_view key, int64_t startsAtUs) {
            int64_t id = IngestOne(transaction, helper, Item(world.feed, key, startsAtUs)).eventId;
            Approve(transaction, helper, id);
            return id;
        };
        addApproved("last-week", nowUs - 7 * kUsPerDay);  // before the one-day look-back
        int64_t tonight = addApproved("tonight", nowUs + 2 * kUsPerHour);
        int64_t inTwoMonths = addApproved("in-two-months", nowUs + 60 * kUsPerDay);
        addApproved("in-four-months", nowUs + 120 * kUsPerDay);  // past the 92-day cap

        EXPECT_EQ(IdsOf(helper.GetUpcomingPublic(transaction, UpcomingQuery())),
                  std::vector<int64_t>{ tonight });

        UpcomingQuery asMuchAsAllowed;
        asMuchAsAllowed.fromUs = nowUs - 30 * kUsPerDay;  // clamped to now - 1 day
        asMuchAsAllowed.toUs = nowUs + 365 * kUsPerDay;   // clamped to from + 92 days
        UpcomingEvents upcoming = helper.GetUpcomingPublic(transaction, asMuchAsAllowed);
        EXPECT_EQ(IdsOf(upcoming), (std::vector<int64_t>{ tonight, inTwoMonths }));
        // The window served comes back, clamped, for the caller to page from.
        EXPECT_GE(upcoming.window.fromUs, nowUs - kUpcomingLookBackDays * kUsPerDay);
        EXPECT_EQ(upcoming.window.toUs - upcoming.window.fromUs,
                  kUpcomingMaxWindowDays * kUsPerDay);
    });
}

// The subscribe feed's window is fixed (EV2 pin): a day back, 60 days out —
// further than the list's 42-day default. Filters still apply.
TEST(EventHelperTest, FeedEventsReachBackADayAndSixtyDaysOut) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("FeedEventsReachBackADayAndSixtyDaysOut", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        int64_t nowUs = NowUs(transaction);
        auto addApproved = [&](std::string_view key, int64_t startsAtUs) {
            IngestItem item = Item(world.feed, key, startsAtUs);
            item.categorySlugs = std::vector<std::string>{ "drag" };
            int64_t id = IngestOne(transaction, helper, item).eventId;
            Approve(transaction, helper, id);
            return id;
        };
        addApproved("two-days-ago", nowUs - 2 * kUsPerDay);
        int64_t thisMorning = addApproved("this-morning", nowUs - 12 * kUsPerHour);
        int64_t inFiftyDays = addApproved("in-fifty-days", nowUs + 50 * kUsPerDay);
        addApproved("in-sixty-one-days", nowUs + 61 * kUsPerDay);
        IngestOne(transaction, helper, Item(world.feed, "pending", nowUs + kUsPerDay));

        // A window in the filters is ignored.
        UpcomingQuery filters;
        filters.fromUs = nowUs + 40 * kUsPerDay;
        filters.toUs = nowUs + 41 * kUsPerDay;
        UpcomingEvents feed = helper.GetFeedEvents(transaction, filters);
        EXPECT_EQ(IdsOf(feed), (std::vector<int64_t>{ thisMorning, inFiftyDays }));
        // now_us() is the wall clock, so the helper's "now" is a little later.
        EXPECT_GE(feed.window.fromUs, nowUs - kFeedLookBackDays * kUsPerDay);
        EXPECT_GE(feed.window.toUs, nowUs + kFeedWindowDays * kUsPerDay);
        EXPECT_LT(feed.window.toUs, nowUs + (kFeedWindowDays + 1) * kUsPerDay);

        filters.categorySlug = "dance";
        EXPECT_TRUE(helper.GetFeedEvents(transaction, filters).events.empty());
        filters.categorySlug = "drag";
        EXPECT_EQ(helper.GetFeedEvents(transaction, filters).events.size(), 2u);
    });
}

TEST(EventHelperTest, FeedFilterNamesAreDisplayNamesInQueryOrder) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("FeedFilterNamesAreDisplayNamesInQueryOrder", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        // The shared world's display names are its slugs, so these differ.
        TableHelpers::Categories(databaseHelper).AddCategory(transaction, {
            { std::string(DbSchema::kCategoriesSlug), "karaoke" },
            { std::string(DbSchema::kCategoriesDisplayName), "Karaoke Nights" },
        });
        TableHelpers::SceneTags(databaseHelper).AddSceneTag(transaction, {
            { std::string(DbSchema::kSceneTagsSlug), "otters" },
            { std::string(DbSchema::kSceneTagsDisplayName), "Otters" },
        });
        TableHelpers::Neighborhoods(databaseHelper).AddNeighborhood(transaction, {
            { std::string(DbSchema::kNeighborhoodsSlug), "fremont" },
            { std::string(DbSchema::kNeighborhoodsDisplayName), "Fremont" },
            { std::string(DbSchema::kNeighborhoodsRegion),
              std::string(DbSchema::kNeighborhoodsRegionSeattleNorth) },
        });

        EXPECT_TRUE(helper.GetFeedFilterNames(transaction, UpcomingQuery()).empty());

        UpcomingQuery all;
        all.categorySlug = "karaoke";
        all.sceneTagSlug = "otters";
        all.neighborhoodSlug = "fremont";
        all.seriesId = world.t4t;
        all.fromUs = 1;
        all.venueId = world.theCuff;
        EXPECT_EQ(helper.GetFeedFilterNames(transaction, all),
                  (std::vector<std::string>{ "Karaoke Nights", "Otters", "Fremont", "T4T" }));

        UpcomingQuery unknown;
        unknown.categorySlug = "no-such-category";
        unknown.seriesId = 999999;
        EXPECT_EQ(helper.GetFeedFilterNames(transaction, unknown),
                  (std::vector<std::string>{ "no-such-category", "999999" }));
    });
}

TEST(EventHelperTest, UpcomingResolvesVenueNeighborhoodAndSeriesInStartOrder) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("UpcomingResolvesVenueNeighborhoodAndSeriesInStartOrder", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        int64_t nowUs = NowUs(transaction);

        IngestItem later = Item(world.cuffSite, "cuff-1", nowUs + 2 * kUsPerDay);
        later.endsAtUs = later.startsAtUs + 3 * kUsPerHour;
        later.description = "Second Saturdays.";
        later.url = "https://example.org/t4t";
        later.costText = "$10";
        later.locationText = "Back patio";
        later.seriesSlug = "t4t";
        IngestItem sooner = Item(world.feed, "feed-1", nowUs + kUsPerDay);
        sooner.venueId = world.sunsetTavern;
        IngestItem nowhere = Item(world.feed, "feed-2", nowUs + 3 * kUsPerDay);
        IngestResult ingested = helper.IngestEvents(transaction, { later, sooner, nowhere });
        ASSERT_TRUE(ingested.ok) << ingested.errorCode;
        for (const IngestItemResult& item : ingested.items) {
            Approve(transaction, helper, item.eventId);
        }

        std::vector<PublicEvent> events =
            helper.GetUpcomingPublic(transaction, UpcomingQuery()).events;
        ASSERT_EQ(events.size(), 3u);
        EXPECT_EQ(IdsOf(events), (std::vector<int64_t>{ ingested.items[1].eventId,
                                                        ingested.items[0].eventId,
                                                        ingested.items[2].eventId }));

        const PublicEvent& t4t = events[1];
        EXPECT_EQ(t4t.title, "Event cuff-1");
        EXPECT_EQ(t4t.description, "Second Saturdays.");
        EXPECT_EQ(t4t.startsAtUs, later.startsAtUs);
        EXPECT_EQ(t4t.endsAtUs, later.endsAtUs);
        EXPECT_EQ(t4t.venueId, world.theCuff);
        EXPECT_EQ(t4t.venueName, "The Cuff");
        EXPECT_EQ(t4t.venueAddress, "1533 13th Ave, Seattle, WA 98122");
        EXPECT_EQ(t4t.neighborhoodSlug, "capitol-hill");
        EXPECT_EQ(t4t.locationText, "Back patio");
        EXPECT_EQ(t4t.url, "https://example.org/t4t");
        EXPECT_EQ(t4t.costText, "$10");
        EXPECT_EQ(t4t.seriesId, world.t4t);
        EXPECT_EQ(t4t.seriesSlug, "t4t");
        EXPECT_EQ(t4t.seriesTitle, "T4T");
        EXPECT_EQ(t4t.origin, DbSchema::kEventsOriginScanned);

        EXPECT_EQ(events[0].neighborhoodSlug, "ballard");
        EXPECT_EQ(events[0].venueAddress, "");  // Sunset Tavern has no address on file
        EXPECT_FALSE(events[0].seriesId.has_value());
        EXPECT_FALSE(events[2].venueId.has_value());
        EXPECT_EQ(events[2].venueName, "");
        EXPECT_EQ(events[2].venueAddress, "");
        EXPECT_FALSE(events[2].endsAtUs.has_value());
    });
}

TEST(EventHelperTest, UpcomingFilters) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("UpcomingFilters", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        int64_t startsAtUs = NowUs(transaction) + kUsPerDay;

        IngestItem atTheCuff = Item(world.cuffSite, "cuff-1", startsAtUs);
        atTheCuff.categorySlugs = std::vector<std::string>{ "drag" };
        atTheCuff.sceneTagSlugs = std::vector<std::string>{ "bears" };
        IngestItem atSunset = Item(world.feed, "feed-1", startsAtUs + kUsPerHour);
        atSunset.venueId = world.sunsetTavern;
        atSunset.categorySlugs = std::vector<std::string>{ "bar" };
        IngestResult ingested = helper.IngestEvents(transaction, { atTheCuff, atSunset });
        ASSERT_TRUE(ingested.ok) << ingested.errorCode;
        int64_t cuffId = ingested.items[0].eventId;
        int64_t sunsetId = ingested.items[1].eventId;
        Approve(transaction, helper, cuffId);
        Approve(transaction, helper, sunsetId);

        auto idsFor = [&](std::function<void(UpcomingQuery&)> filter) {
            UpcomingQuery query;
            filter(query);
            return IdsOf(helper.GetUpcomingPublic(transaction, query));
        };
        using Ids = std::vector<int64_t>;
        EXPECT_EQ(idsFor([](UpcomingQuery&) {}), (Ids{ cuffId, sunsetId }));
        EXPECT_EQ(idsFor([](UpcomingQuery& q) { q.categorySlug = "drag"; }), Ids{ cuffId });
        EXPECT_EQ(idsFor([](UpcomingQuery& q) { q.categorySlug = "bar"; }), Ids{ sunsetId });
        EXPECT_EQ(idsFor([](UpcomingQuery& q) { q.sceneTagSlug = "bears"; }), Ids{ cuffId });
        EXPECT_EQ(idsFor([](UpcomingQuery& q) { q.neighborhoodSlug = "ballard"; }), Ids{ sunsetId });
        EXPECT_EQ(idsFor([&](UpcomingQuery& q) { q.venueId = world.theCuff; }), Ids{ cuffId });
        EXPECT_EQ(idsFor([](UpcomingQuery& q) { q.categorySlug = "no-such-category"; }), Ids{});
        EXPECT_EQ(idsFor([](UpcomingQuery& q) {
                      q.categorySlug = "drag";
                      q.neighborhoodSlug = "ballard";
                  }),
                  Ids{});
    });
}

// The OQ5 inheritance pin: an instance with no assignments of its own matches
// (and carries) its series'; own categories override, per axis, while scene
// tags still inherit.
TEST(EventHelperTest, InstancesInheritTheirSeriesAssignmentsPerAxis) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("InstancesInheritTheirSeriesAssignmentsPerAxis", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        int64_t startsAtUs = NowUs(transaction) + kUsPerDay;

        IngestItem plain = Item(world.cuffSite, "t4t-plain", startsAtUs);
        plain.seriesSlug = "t4t";
        IngestItem dragNight = Item(world.cuffSite, "t4t-drag", startsAtUs + kUsPerHour);
        dragNight.seriesSlug = "t4t";
        dragNight.categorySlugs = std::vector<std::string>{ "drag" };
        IngestItem unrelated = Item(world.feed, "feed-1", startsAtUs + 2 * kUsPerHour);
        IngestResult ingested = helper.IngestEvents(transaction, { plain, dragNight, unrelated });
        ASSERT_TRUE(ingested.ok) << ingested.errorCode;
        int64_t plainId = ingested.items[0].eventId;
        int64_t dragId = ingested.items[1].eventId;
        int64_t unrelatedId = ingested.items[2].eventId;
        for (const IngestItemResult& item : ingested.items) {
            Approve(transaction, helper, item.eventId);
        }

        std::vector<PublicEvent> events =
            helper.GetUpcomingPublic(transaction, UpcomingQuery()).events;
        const PublicEvent* plainEvent = FindEvent(events, plainId);
        const PublicEvent* dragEvent = FindEvent(events, dragId);
        ASSERT_NE(plainEvent, nullptr);
        ASSERT_NE(dragEvent, nullptr);
        EXPECT_EQ(plainEvent->categorySlugs, std::vector<std::string>{ "dance" });
        EXPECT_EQ(plainEvent->sceneTagSlugs, std::vector<std::string>{ "trans" });
        EXPECT_EQ(dragEvent->categorySlugs, std::vector<std::string>{ "drag" });
        EXPECT_EQ(dragEvent->sceneTagSlugs, std::vector<std::string>{ "trans" });

        using Ids = std::vector<int64_t>;
        auto idsFor = [&](std::function<void(UpcomingQuery&)> filter) {
            UpcomingQuery query;
            filter(query);
            return IdsOf(helper.GetUpcomingPublic(transaction, query));
        };
        EXPECT_EQ(idsFor([](UpcomingQuery& q) { q.categorySlug = "dance"; }), Ids{ plainId });
        EXPECT_EQ(idsFor([](UpcomingQuery& q) { q.categorySlug = "drag"; }), Ids{ dragId });
        EXPECT_EQ(idsFor([](UpcomingQuery& q) { q.sceneTagSlug = "trans"; }),
                  (Ids{ plainId, dragId }));
        EXPECT_EQ(idsFor([&](UpcomingQuery& q) { q.seriesId = world.t4t; }),
                  (Ids{ plainId, dragId }));
        EXPECT_EQ(idsFor([](UpcomingQuery&) {}), (Ids{ plainId, dragId, unrelatedId }));
    });
}

// ---- Detail pages ----

TEST(EventHelperTest, EventDetailReturnsAnyStatusWithItsReviewFields) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("EventDetailReturnsAnyStatusWithItsReviewFields", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        IngestItem item = Item(world.cuffSite, "cuff-1", NowUs(transaction) + kUsPerDay);
        item.seriesSlug = "t4t";
        int64_t eventId = IngestOne(transaction, helper, item).eventId;

        std::optional<EventDetail> pending = helper.GetEventDetail(transaction, eventId);
        ASSERT_TRUE(pending.has_value());
        EXPECT_EQ(pending->status, DbSchema::kEventsStatusPending);
        EXPECT_EQ(pending->reviewNotes, "");
        // The same resolved public shape the list carries.
        EXPECT_EQ(pending->event.id, eventId);
        EXPECT_EQ(pending->event.venueName, "The Cuff");
        EXPECT_EQ(pending->event.neighborhoodSlug, "capitol-hill");
        EXPECT_EQ(pending->event.seriesSlug, "t4t");
        EXPECT_EQ(pending->event.categorySlugs, std::vector<std::string>{ "dance" });

        ASSERT_TRUE(helper.ReviewEvent(transaction, eventId, ReviewAction::Reject,
                                       kReviewerPersonId, "Duplicate").ok);
        std::optional<EventDetail> rejected = helper.GetEventDetail(transaction, eventId);
        ASSERT_TRUE(rejected.has_value());
        EXPECT_EQ(rejected->status, DbSchema::kEventsStatusRejected);
        EXPECT_EQ(rejected->reviewNotes, "Duplicate");

        EXPECT_FALSE(helper.GetEventDetail(transaction, 999999).has_value());
    });
}

TEST(EventHelperTest, ActiveSeriesCarryTheirOwnSlugsAndPlaceInTitleOrder) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ActiveSeriesCarryTheirOwnSlugsAndPlaceInTitleOrder", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        TableHelpers::Series series(databaseHelper);
        int64_t bearHappyHour = series.AddSeries(transaction, {
            { std::string(DbSchema::kSeriesTitle), "Bear Happy Hour" },
            { std::string(DbSchema::kSeriesSlug), "bear-happy-hour" },
            { std::string(DbSchema::kSeriesCadenceText), "Fridays" },
            { std::string(DbSchema::kSeriesVenueId), StringFromInt(world.sunsetTavern) },
            { std::string(DbSchema::kSeriesStatus), std::string(DbSchema::kFreshnessStatusSeasonal) },
        });
        series.AddSeries(transaction, {
            { std::string(DbSchema::kSeriesTitle), "Closed Night" },
            { std::string(DbSchema::kSeriesSlug), "closed-night" },
            { std::string(DbSchema::kSeriesStatus), std::string(DbSchema::kFreshnessStatusClosed) },
        });

        std::vector<PublicSeries> active = helper.GetActiveSeries(transaction).series;
        ASSERT_EQ(active.size(), 2u);
        const PublicSeries& bears = active[0];  // "Bear…" sorts before "T4T"
        EXPECT_EQ(bears.id, bearHappyHour);
        EXPECT_EQ(bears.slug, "bear-happy-hour");
        EXPECT_EQ(bears.cadenceText, "Fridays");
        EXPECT_EQ(bears.venueId, world.sunsetTavern);
        EXPECT_EQ(bears.venueName, "Sunset Tavern");
        EXPECT_EQ(bears.neighborhoodSlug, "ballard");
        EXPECT_EQ(bears.status, DbSchema::kFreshnessStatusSeasonal);
        EXPECT_TRUE(bears.categorySlugs.empty());

        const PublicSeries& t4t = active[1];
        EXPECT_EQ(t4t.id, world.t4t);
        EXPECT_EQ(t4t.categorySlugs, std::vector<std::string>{ "dance" });
        EXPECT_EQ(t4t.sceneTagSlugs, std::vector<std::string>{ "trans" });
        EXPECT_FALSE(t4t.venueId.has_value());
        EXPECT_EQ(t4t.venueName, "");
    });
}

TEST(EventHelperTest, SeriesDetailCarriesOnlyItsApprovedUpcomingInstances) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SeriesDetailCarriesOnlyItsApprovedUpcomingInstances", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        int64_t startsAtUs = NowUs(transaction) + kUsPerDay;
        IngestItem approved = Item(world.cuffSite, "t4t-1", startsAtUs);
        approved.seriesSlug = "t4t";
        IngestItem pending = Item(world.cuffSite, "t4t-2", startsAtUs + kUsPerHour);
        pending.seriesSlug = "t4t";
        IngestItem elsewhere = Item(world.feed, "feed-1", startsAtUs);
        IngestResult ingested = helper.IngestEvents(transaction, { approved, pending, elsewhere });
        ASSERT_TRUE(ingested.ok) << ingested.errorCode;
        Approve(transaction, helper, ingested.items[0].eventId);
        Approve(transaction, helper, ingested.items[2].eventId);

        std::optional<SeriesDetail> detail = helper.GetSeriesDetail(transaction, "t4t");
        ASSERT_TRUE(detail.has_value());
        EXPECT_EQ(detail->series.id, world.t4t);
        EXPECT_EQ(detail->series.title, "T4T");
        EXPECT_EQ(IdsOf(detail->upcoming), std::vector<int64_t>{ ingested.items[0].eventId });

        // A closed series keeps its page.
        TableHelpers::Series(databaseHelper).AddSeries(transaction, {
            { std::string(DbSchema::kSeriesTitle), "Closed Night" },
            { std::string(DbSchema::kSeriesSlug), "closed-night" },
            { std::string(DbSchema::kSeriesStatus), std::string(DbSchema::kFreshnessStatusClosed) },
        });
        std::optional<SeriesDetail> closed = helper.GetSeriesDetail(transaction, "closed-night");
        ASSERT_TRUE(closed.has_value());
        EXPECT_EQ(closed->series.status, DbSchema::kFreshnessStatusClosed);
        EXPECT_TRUE(closed->upcoming.events.empty());

        EXPECT_FALSE(helper.GetSeriesDetail(transaction, "no-such-series").has_value());
    });
}

// ---- CM3: photos, video and galleries ----

std::optional<PhotoRef> PhotoOf(const std::vector<PublicEvent>& events, int64_t id) {
    const PublicEvent* event = FindEvent(events, id);
    EXPECT_NE(event, nullptr) << id;
    return event ? event->photo : std::nullopt;
}

void ExpectPhoto(const std::optional<PhotoRef>& photo, std::string_view table, int64_t id) {
    ASSERT_TRUE(photo.has_value()) << table << " " << id;
    EXPECT_EQ(photo->table, table);
    EXPECT_EQ(photo->id, id);
}

std::vector<std::string> AltTexts(const std::vector<GalleryPhoto>& gallery) {
    std::vector<std::string> altTexts;
    for (const GalleryPhoto& photo : gallery) {
        altTexts.push_back(photo.altText);
    }
    return altTexts;
}

// An uploaded gallery picture on one parent (exactly one of the ids is set).
void AddGalleryPicture(Transaction& transaction, DatabaseHelper databaseHelper, int64_t eventId,
                       int64_t seriesId, std::string_view altText, bool upload = true) {
    NewGalleryPhoto photo;
    photo.eventId = eventId;
    photo.seriesId = seriesId;
    photo.altText = std::string(altText);
    photo.consentConfirmed = true;
    AddGalleryPhotoResult added =
        EventGalleryHelper(databaseHelper).AddGalleryPhoto(transaction, photo, kReviewerPersonId, 12);
    ASSERT_TRUE(added.ok) << added.errorCode;
    if (upload) {
        TableHelpers::PhotoTest::AttachTestPhoto(
            transaction, databaseHelper, DbSchema::kEventGalleryPhotosTable, added.id);
    }
}

// OQ2: an event shows its own photo, else its series', else its venue's.
TEST(EventHelperTest, ListsCarryTheEventsOwnPhotoElseItsSeriesElseItsVenues) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ListsCarryTheEventsOwnPhotoElseItsSeriesElseItsVenues", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        const int64_t startsAtUs = NowUs(transaction) + kUsPerDay;
        IngestItem own = Item(world.cuffSite, "own", startsAtUs);
        own.seriesSlug = "t4t";
        IngestItem fromSeries = Item(world.cuffSite, "from-series", startsAtUs + kUsPerHour);
        fromSeries.seriesSlug = "t4t";
        IngestItem fromVenue = Item(world.cuffSite, "from-venue", startsAtUs + 2 * kUsPerHour);
        IngestItem none = Item(world.feed, "none", startsAtUs + 3 * kUsPerHour);
        IngestResult ingested = helper.IngestEvents(transaction, { own, fromSeries, fromVenue, none });
        ASSERT_TRUE(ingested.ok) << ingested.errorCode;
        for (const IngestItemResult& item : ingested.items) {
            Approve(transaction, helper, item.eventId);
        }
        const int64_t ownId = ingested.items[0].eventId;
        TableHelpers::PhotoTest::AttachTestPhoto(transaction, databaseHelper, DbSchema::kEventsTable, ownId);
        TableHelpers::PhotoTest::AttachTestPhoto(transaction, databaseHelper, DbSchema::kSeriesTable, world.t4t);
        TableHelpers::PhotoTest::AttachTestPhoto(transaction, databaseHelper, DbSchema::kVenuesTable, world.theCuff);

        std::vector<PublicEvent> events = helper.GetUpcomingPublic(transaction, {}).events;
        ExpectPhoto(PhotoOf(events, ownId), DbSchema::kEventsTable, ownId);
        ExpectPhoto(PhotoOf(events, ingested.items[1].eventId), DbSchema::kSeriesTable, world.t4t);
        ExpectPhoto(PhotoOf(events, ingested.items[2].eventId), DbSchema::kVenuesTable, world.theCuff);
        EXPECT_FALSE(PhotoOf(events, ingested.items[3].eventId).has_value());

        // The detail read resolves it the same way.
        std::optional<EventDetail> detail = helper.GetEventDetail(transaction, ingested.items[1].eventId);
        ASSERT_TRUE(detail.has_value());
        ExpectPhoto(detail->event.photo, DbSchema::kSeriesTable, world.t4t);
    });
}

// A series shows its own photo, else its venue's.
TEST(EventHelperTest, SeriesCarryTheirOwnPhotoElseTheirVenues) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SeriesCarryTheirOwnPhotoElseTheirVenues", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        int64_t atTheCuff = TableHelpers::Series(databaseHelper).AddSeries(transaction, {
            { std::string(DbSchema::kSeriesTitle), "Leather Night" },
            { std::string(DbSchema::kSeriesSlug), "leather-night" },
            { std::string(DbSchema::kSeriesVenueId), StringFromInt(world.theCuff) },
        });
        TableHelpers::PhotoTest::AttachTestPhoto(transaction, databaseHelper, DbSchema::kSeriesTable, world.t4t);
        TableHelpers::PhotoTest::AttachTestPhoto(transaction, databaseHelper, DbSchema::kVenuesTable, world.theCuff);

        std::vector<PublicSeries> active = helper.GetActiveSeries(transaction).series;
        ASSERT_EQ(active.size(), 2u);
        const PublicSeries& leather = active[0];  // "Leather…" sorts before "T4T"
        ASSERT_EQ(leather.id, atTheCuff);
        ExpectPhoto(leather.photo, DbSchema::kVenuesTable, world.theCuff);
        ExpectPhoto(active[1].photo, DbSchema::kSeriesTable, world.t4t);

        std::optional<SeriesDetail> detail = helper.GetSeriesDetail(transaction, "t4t");
        ASSERT_TRUE(detail.has_value());
        ExpectPhoto(detail->series.photo, DbSchema::kSeriesTable, world.t4t);
    });
}

// An event plays its own video, else its series'.
TEST(EventHelperTest, VideoIsTheEventsOwnElseItsSeries) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("VideoIsTheEventsOwnElseItsSeries", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        TableHelpers::Series(databaseHelper).UpdateSeries(transaction, world.t4t, {
            { std::string(DbSchema::kSeriesVideoUrl), "https://vimeo.com/76979871" } });
        const int64_t startsAtUs = NowUs(transaction) + kUsPerDay;
        IngestItem own = Item(world.cuffSite, "own", startsAtUs);
        own.seriesSlug = "t4t";
        IngestItem fromSeries = Item(world.cuffSite, "from-series", startsAtUs + kUsPerHour);
        fromSeries.seriesSlug = "t4t";
        IngestItem none = Item(world.feed, "none", startsAtUs + 2 * kUsPerHour);
        IngestResult ingested = helper.IngestEvents(transaction, { own, fromSeries, none });
        ASSERT_TRUE(ingested.ok) << ingested.errorCode;
        for (const IngestItemResult& item : ingested.items) {
            Approve(transaction, helper, item.eventId);
        }
        TableHelpers::Events(databaseHelper).UpdateEvent(transaction, ingested.items[0].eventId, {
            { std::string(DbSchema::kEventsVideoUrl), "https://www.youtube.com/watch?v=dQw4w9WgXcQ" } });

        std::vector<PublicEvent> events = helper.GetUpcomingPublic(transaction, {}).events;
        const PublicEvent* ownEvent = FindEvent(events, ingested.items[0].eventId);
        ASSERT_NE(ownEvent, nullptr);
        ASSERT_TRUE(ownEvent->video.has_value());
        EXPECT_EQ(ownEvent->video->provider, kVideoProviderYoutube);
        EXPECT_EQ(ownEvent->video->id, "dQw4w9WgXcQ");
        const PublicEvent* seriesEvent = FindEvent(events, ingested.items[1].eventId);
        ASSERT_NE(seriesEvent, nullptr);
        ASSERT_TRUE(seriesEvent->video.has_value());
        EXPECT_EQ(seriesEvent->video->provider, kVideoProviderVimeo);
        EXPECT_EQ(seriesEvent->video->id, "76979871");
        const PublicEvent* noneEvent = FindEvent(events, ingested.items[2].eventId);
        ASSERT_NE(noneEvent, nullptr);
        EXPECT_FALSE(noneEvent->video.has_value());

        std::optional<SeriesDetail> detail = helper.GetSeriesDetail(transaction, "t4t");
        ASSERT_TRUE(detail.has_value());
        ASSERT_TRUE(detail->series.video.has_value());
        EXPECT_EQ(detail->series.video->id, "76979871");
    });
}

// OQ7: an event shows its own gallery, else its series'; a series page shows
// its own. Rows still waiting for their picture don't count.
TEST(EventHelperTest, DetailGalleryIsTheEventsOwnElseItsSeries) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DetailGalleryIsTheEventsOwnElseItsSeries", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        const int64_t startsAtUs = NowUs(transaction) + kUsPerDay;
        IngestItem own = Item(world.cuffSite, "own", startsAtUs);
        own.seriesSlug = "t4t";
        IngestItem fromSeries = Item(world.cuffSite, "from-series", startsAtUs + kUsPerHour);
        fromSeries.seriesSlug = "t4t";
        IngestItem waiting = Item(world.cuffSite, "waiting", startsAtUs + 2 * kUsPerHour);
        waiting.seriesSlug = "t4t";
        IngestItem none = Item(world.feed, "none", startsAtUs + 3 * kUsPerHour);
        IngestResult ingested = helper.IngestEvents(transaction, { own, fromSeries, waiting, none });
        ASSERT_TRUE(ingested.ok) << ingested.errorCode;
        const int64_t ownId = ingested.items[0].eventId;
        AddGalleryPicture(transaction, databaseHelper, ownId, 0, "own first");
        AddGalleryPicture(transaction, databaseHelper, ownId, 0, "own second");
        AddGalleryPicture(transaction, databaseHelper, 0, world.t4t, "series");
        AddGalleryPicture(transaction, databaseHelper, ingested.items[2].eventId, 0, "not yet", false);

        auto galleryOf = [&](int64_t eventId) {
            std::optional<EventDetail> detail = helper.GetEventDetail(transaction, eventId);
            EXPECT_TRUE(detail.has_value()) << eventId;
            return detail ? AltTexts(detail->gallery) : std::vector<std::string>();
        };
        // Pending: the gallery rides along for a curator's preview; the
        // endpoint shows the page (and so the gallery) only when it's public.
        EXPECT_EQ(galleryOf(ownId), (std::vector<std::string>{ "own first", "own second" }));
        EXPECT_EQ(galleryOf(ingested.items[1].eventId), std::vector<std::string>{ "series" });
        EXPECT_EQ(galleryOf(ingested.items[2].eventId), std::vector<std::string>{ "series" });
        EXPECT_TRUE(galleryOf(ingested.items[3].eventId).empty());

        std::optional<SeriesDetail> seriesDetail = helper.GetSeriesDetail(transaction, "t4t");
        ASSERT_TRUE(seriesDetail.has_value());
        EXPECT_EQ(AltTexts(seriesDetail->gallery), std::vector<std::string>{ "series" });
    });
}

// CM3 Phase 2 §9 — the curator's event finder.
std::vector<std::string> FinderTitles(const std::vector<CuratorEventMatch>& matches) {
    std::vector<std::string> titles;
    for (const CuratorEventMatch& match : matches) titles.push_back(match.event.title);
    return titles;
}

TEST(EventHelperTest, ClampCuratorFinderLimitDefaultsAndCaps) {
    EXPECT_EQ(ClampCuratorFinderLimit(0), kCuratorFinderDefaultLimit);
    EXPECT_EQ(ClampCuratorFinderLimit(-5), kCuratorFinderDefaultLimit);
    EXPECT_EQ(ClampCuratorFinderLimit(1), 1);
    EXPECT_EQ(ClampCuratorFinderLimit(10), 10);
    EXPECT_EQ(ClampCuratorFinderLimit(kCuratorFinderMaxLimit), kCuratorFinderMaxLimit);
    EXPECT_EQ(ClampCuratorFinderLimit(kCuratorFinderMaxLimit + 1), kCuratorFinderMaxLimit);
}

TEST(EventHelperTest, FindForCuratorsTellsEventsApartByDateVenueSeriesAndStatus) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("FindForCuratorsTellsEventsApartByDateVenueSeriesAndStatus", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        const int64_t now = NowUs(transaction);

        // Three dates of one series, all titled alike (Mason's Board Game
        // Night), plus an unrelated event the search mustn't find.
        auto add = [&](std::string_view key, int64_t startsAtUs, std::string_view title,
                       std::optional<int64_t> venueId, std::optional<std::string> locationText) {
            IngestItem item = Item(world.feed, key, startsAtUs);
            item.title = std::string(title);
            item.venueId = venueId;
            item.locationText = locationText;
            item.seriesSlug = "t4t";
            return IngestOne(transaction, helper, item).eventId;
        };
        int64_t nextWeek = add("next-week", now + 7 * kUsPerDay, "Board Game Night", world.theCuff, std::nullopt);
        int64_t tomorrow = add("tomorrow", now + kUsPerDay, "Board Game Night", std::nullopt,
                               std::string("Volunteer Park"));
        int64_t lastWeek = add("last-week", now - 7 * kUsPerDay, "Board Game Night", world.sunsetTavern,
                               std::nullopt);
        IngestOne(transaction, helper, Item(world.feed, "other", now + kUsPerDay));
        Approve(transaction, helper, tomorrow);
        ASSERT_TRUE(helper.ReviewEvent(transaction, lastWeek, ReviewAction::Reject, kReviewerPersonId, "no").ok);

        // Trimmed, any case.
        std::vector<CuratorEventMatch> matches = helper.FindForCurators(transaction, "  board GAME ", 10);
        ASSERT_EQ(matches.size(), 3u);
        EXPECT_EQ(matches[0].event.id, tomorrow);
        EXPECT_EQ(matches[0].status, "approved");
        EXPECT_EQ(matches[0].event.locationText, "Volunteer Park");
        EXPECT_EQ(matches[0].event.venueName, "");
        EXPECT_EQ(matches[1].event.id, nextWeek);
        EXPECT_EQ(matches[1].status, "pending");
        EXPECT_EQ(matches[1].event.venueName, "The Cuff");
        // The past comes last, in every status.
        EXPECT_EQ(matches[2].event.id, lastWeek);
        EXPECT_EQ(matches[2].status, "rejected");
        EXPECT_EQ(matches[2].event.venueName, "Sunset Tavern");
        for (const CuratorEventMatch& match : matches) {
            EXPECT_EQ(match.event.seriesTitle, "T4T") << match.event.id;
            EXPECT_GT(match.event.startsAtUs, 0) << match.event.id;
        }

        EXPECT_EQ(helper.FindForCurators(transaction, "board game", 1).size(), 1u);
    });
}

TEST(EventHelperTest, FindForCuratorsWithoutASearchListsWhatIsComingUp) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("FindForCuratorsWithoutASearchListsWhatIsComingUp", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventHelper helper(databaseHelper);
        const int64_t now = NowUs(transaction);

        IngestOne(transaction, helper, Item(world.feed, "in-two-days", now + 2 * kUsPerDay));
        IngestOne(transaction, helper, Item(world.feed, "tomorrow", now + kUsPerDay));
        IngestOne(transaction, helper, Item(world.feed, "yesterday", now - kUsPerDay));

        for (std::string_view blank : { "", "   " }) {
            EXPECT_EQ(FinderTitles(helper.FindForCurators(transaction, blank, 0)),
                      std::vector<std::string>({ "Event tomorrow", "Event in-two-days" }))
                << "[" << blank << "]";
        }
        EXPECT_EQ(FinderTitles(helper.FindForCurators(transaction, "", 1)),
                  std::vector<std::string>({ "Event tomorrow" }));
    });
}

// --- EV7: 18+ events ---

void MakeAdultVenue(Transaction& transaction, DatabaseHelper databaseHelper, int64_t venueId) {
    TableHelpers::VenueProfiles(databaseHelper).AddProfile(transaction, {
        { std::string(DbSchema::kVenueProfilesVenueId), StringFromInt(venueId) },
        { std::string(DbSchema::kVenueProfilesSlug), "venue-" + StringFromInt(venueId) },
        { std::string(DbSchema::kVenueProfilesAdult), "true" },
    });
}

int64_t AddListed(Transaction& transaction, EventHelper& helper, IngestItem item, bool adult) {
    item.adult = adult;
    const int64_t id = IngestOne(transaction, helper, item).eventId;
    Approve(transaction, helper, id);
    return id;
}

// The item, then the source, then the venue.
TEST(EventHelperTest, AdultOnCreationIsTheItemsThenTheSourcesThenTheVenues) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AdultOnCreation", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, db);
        MakeAdultVenue(transaction, db, world.theCuff);
        const int64_t adultFeed = TableHelpers::EventSources(db).AddSource(transaction, {
            { std::string(DbSchema::kEventSourcesName), "Example Studio" },
            { std::string(DbSchema::kEventSourcesKind), std::string(DbSchema::kEventSourcesKindIcsFeed) },
            { std::string(DbSchema::kEventSourcesDefaultAdult), "true" },
        });
        EventHelper helper(db);
        const int64_t start = NowUs(transaction) + kUsPerDay;
        auto adultOf = [&](int64_t source, std::string_view key, std::optional<int64_t> venue,
                           std::optional<bool> stated) {
            IngestItem item = Item(source, key, start);
            item.venueId = venue;
            item.adult = stated;
            const int64_t id = IngestOne(transaction, helper, item).eventId;
            return ColumnOf(TableHelpers::Events(db).GetEvent(transaction, id), DbSchema::kEventsAdult);
        };
        EXPECT_EQ(adultOf(world.feed, "plain", world.sunsetTavern, std::nullopt), "f");
        EXPECT_EQ(adultOf(world.feed, "venue", world.theCuff, std::nullopt), "t");
        // The source's own venue counts as the venue.
        EXPECT_EQ(adultOf(world.cuffSite, "site", std::nullopt, std::nullopt), "t");
        EXPECT_EQ(adultOf(adultFeed, "source", world.sunsetTavern, std::nullopt), "t");
        EXPECT_EQ(adultOf(adultFeed, "said-no", world.theCuff, false), "f");
        EXPECT_EQ(adultOf(world.feed, "said-yes", world.sunsetTavern, true), "t");
    });
}

// The mark is the curator's once the event exists, both ways.
TEST(EventHelperTest, AReimportNeverChangesTheAdultMark) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AReimportKeepsAdult", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, db);
        EventHelper helper(db);
        TableHelpers::Events events(db);
        for (bool curatorSays : { false, true }) {
            IngestItem item = Item(world.feed, curatorSays ? "marked" : "cleared", NowUs(transaction) + kUsPerDay);
            item.adult = !curatorSays;
            const int64_t id = IngestOne(transaction, helper, item).eventId;
            events.UpdateEvent(transaction, id, {
                { std::string(DbSchema::kEventsAdult), curatorSays ? "true" : "false" } });
            EXPECT_EQ(IngestOne(transaction, helper, item).outcome, kIngestOutcomeUnchanged);
            item.title = "Renamed";
            EXPECT_EQ(IngestOne(transaction, helper, item).outcome, kIngestOutcomeUpdated);
            EXPECT_EQ(ColumnOf(events.GetEvent(transaction, id), DbSchema::kEventsAdult),
                      curatorSays ? "t" : "f");
        }
    });
}

// Pin-down 4's list rows: left out, with a flag that says so only while the
// switch is on and only when the same filters would have matched.
TEST(EventHelperTest, UpcomingLeavesOutAdultEventsAndSaysWhen) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("UpcomingAdult", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, db);
        EventHelper off(db, 365, false);
        EventHelper on(db, 365, true);
        const int64_t start = NowUs(transaction) + kUsPerDay;
        const int64_t plain = AddListed(transaction, off, Item(world.feed, "plain", start), false);
        IngestItem rope = Item(world.feed, "rope", start + kUsPerHour);
        rope.categorySlugs = std::vector<std::string>{ "bar" };
        rope.venueId = world.theCuff;
        const int64_t adult = AddListed(transaction, off, rope, true);

        for (AdultVisibility visibility :
             { AdultVisibility::kHide, AdultVisibility::kGate, AdultVisibility::kInclude }) {
            UpcomingEvents upcoming = off.GetUpcomingPublic(transaction, {}, visibility);
            EXPECT_EQ(IdsOf(upcoming), std::vector<int64_t>{ plain });
            EXPECT_FALSE(upcoming.adultHidden) << "nothing hints at it with the switch off";
        }
        UpcomingEvents hidden = on.GetUpcomingPublic(transaction, {});
        EXPECT_EQ(IdsOf(hidden), std::vector<int64_t>{ plain });
        EXPECT_FALSE(hidden.events[0].adult);
        EXPECT_TRUE(hidden.adultHidden);
        UpcomingEvents shown = on.GetUpcomingPublic(transaction, {}, AdultVisibility::kInclude);
        EXPECT_EQ(IdsOf(shown), (std::vector<int64_t>{ plain, adult }));
        EXPECT_TRUE(shown.events[1].adult);
        EXPECT_FALSE(shown.adultHidden);

        UpcomingQuery query;
        query.categorySlug = "bar";
        EXPECT_TRUE(on.GetUpcomingPublic(transaction, query).adultHidden);
        query.categorySlug = "drag";
        EXPECT_FALSE(on.GetUpcomingPublic(transaction, query).adultHidden);
        query = {};
        query.venueId = world.theCuff;
        EXPECT_TRUE(on.GetUpcomingPublic(transaction, query).adultHidden);
        query.venueId = world.sunsetTavern;
        EXPECT_FALSE(on.GetUpcomingPublic(transaction, query).adultHidden);

        // The feed never has it, whoever asks.
        EXPECT_EQ(IdsOf(on.GetFeedEvents(transaction, {})), std::vector<int64_t>{ plain });
        // The curators' search always does, marked.
        const std::vector<CuratorEventMatch> found = off.FindForCurators(transaction, "rope", 10);
        ASSERT_EQ(found.size(), 1u);
        EXPECT_TRUE(found[0].event.adult);
    });
}

// The page is full although 18+ events fell inside it.
TEST(EventHelperTest, APastPageCountsOnlyWhatItShows) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("PastAdult", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, db);
        EventHelper off(db, 365, false);
        EventHelper on(db, 365, true);
        const int64_t nowUs = NowUs(transaction);
        std::vector<int64_t> plain;
        std::vector<int64_t> all;
        for (int index = 1; index <= 6; ++index) {
            const bool adult = index % 2 == 0;
            const int64_t id = AddListed(transaction, off,
                Item(world.feed, "past-" + StringFromInt(index), nowUs - index * kUsPerDay), adult);
            all.push_back(id);
            if (!adult) plain.push_back(id);
        }
        PastQuery query;
        query.limit = 2;
        PastEvents first = on.GetPastPublic(transaction, query);
        EXPECT_EQ(IdsOf(first.events), (std::vector<int64_t>{ plain[0], plain[1] }));
        EXPECT_TRUE(first.hasMore);
        EXPECT_TRUE(first.adultHidden);
        query.offset = 2;
        PastEvents second = on.GetPastPublic(transaction, query);
        EXPECT_EQ(IdsOf(second.events), std::vector<int64_t>{ plain[2] });
        EXPECT_FALSE(second.hasMore);

        // Nothing hidden matches a filter none of them fit.
        query = {};
        query.categorySlug = "drag";
        EXPECT_FALSE(on.GetPastPublic(transaction, query).adultHidden);

        query = {};
        PastEvents included = on.GetPastPublic(transaction, query, AdultVisibility::kInclude);
        EXPECT_EQ(IdsOf(included.events), all);
        EXPECT_FALSE(included.adultHidden);
        PastEvents switchedOff = off.GetPastPublic(transaction, query, AdultVisibility::kInclude);
        EXPECT_EQ(IdsOf(switchedOff.events), plain);
        EXPECT_FALSE(switchedOff.adultHidden);
    });
}

TEST(EventHelperTest, AnAdultEventsDetailIsGatedOrOpenOrNotPublic) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AdultDetail", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, db);
        EventHelper off(db, 365, false);
        EventHelper on(db, 365, true);
        const int64_t start = NowUs(transaction) + kUsPerDay;
        const int64_t adult = AddListed(transaction, off, Item(world.feed, "rope", start), true);
        const int64_t plain = AddListed(transaction, off, Item(world.feed, "plain", start), false);
        auto check = [&](EventHelper& helper, int64_t id, AdultVisibility visibility,
                         bool isPublic, bool gated) {
            const std::optional<EventDetail> detail = helper.GetEventDetail(transaction, id, visibility);
            ASSERT_TRUE(detail.has_value());
            EXPECT_EQ(detail->isPublic, isPublic);
            EXPECT_EQ(detail->gated, gated);
        };
        check(off, adult, AdultVisibility::kGate, false, false);
        check(off, adult, AdultVisibility::kInclude, false, false);
        check(on, adult, AdultVisibility::kHide, false, false);
        check(on, adult, AdultVisibility::kGate, true, true);
        check(on, adult, AdultVisibility::kInclude, true, false);
        check(on, plain, AdultVisibility::kGate, true, false);
        check(off, plain, AdultVisibility::kHide, true, false);
    });
}

TEST(EventHelperTest, SeriesPagesAndTheIndexFollowTheAdultRule) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AdultSeries", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, db);
        EventHelper off(db, 365, false);
        EventHelper on(db, 365, true);
        const int64_t ropeSeries = TableHelpers::Series(db).AddSeries(transaction, {
            { std::string(DbSchema::kSeriesTitle), "Rope Nights" },
            { std::string(DbSchema::kSeriesSlug), "rope-nights" },
            { std::string(DbSchema::kSeriesAdult), "true" } });
        const int64_t start = NowUs(transaction) + kUsPerDay;
        auto dateOf = [&](std::string_view slug, std::string_view key, bool adult) {
            IngestItem item = Item(world.feed, key, start);
            item.seriesSlug = std::string(slug);
            return AddListed(transaction, off, item, adult);
        };
        const int64_t ropeDate = dateOf("rope-nights", "rope", false);
        const int64_t plainDate = dateOf("t4t", "plain", false);
        const int64_t oneAdultDate = dateOf("t4t", "adult", true);

        // The index.
        SeriesIndex index = on.GetActiveSeries(transaction);
        ASSERT_EQ(index.series.size(), 1u);
        EXPECT_EQ(index.series[0].slug, "t4t");
        EXPECT_TRUE(index.adultHidden);
        index = on.GetActiveSeries(transaction, AdultVisibility::kInclude);
        EXPECT_EQ(index.series.size(), 2u);
        EXPECT_FALSE(index.adultHidden);
        index = off.GetActiveSeries(transaction, AdultVisibility::kInclude);
        EXPECT_EQ(index.series.size(), 1u);
        EXPECT_FALSE(index.adultHidden);

        // An 18+ series' page: gated as a whole, with all its dates.
        std::optional<SeriesDetail> rope =
            on.GetSeriesDetail(transaction, "rope-nights", AdultVisibility::kGate);
        EXPECT_TRUE(rope->isPublic);
        EXPECT_TRUE(rope->gated);
        EXPECT_EQ(IdsOf(rope->upcoming), std::vector<int64_t>{ ropeDate });
        EXPECT_TRUE(rope->upcoming.events[0].adult) << "an event is 18+ when its series is";
        EXPECT_FALSE(rope->upcoming.adultHidden);
        EXPECT_FALSE(on.GetSeriesDetail(transaction, "rope-nights", AdultVisibility::kInclude)->gated);
        EXPECT_FALSE(off.GetSeriesDetail(transaction, "rope-nights", AdultVisibility::kGate)->isPublic);

        // A plain series' page: open, without its 18+ date.
        std::optional<SeriesDetail> t4t =
            on.GetSeriesDetail(transaction, "t4t", AdultVisibility::kGate);
        EXPECT_TRUE(t4t->isPublic);
        EXPECT_FALSE(t4t->gated);
        EXPECT_EQ(IdsOf(t4t->upcoming), std::vector<int64_t>{ plainDate });
        EXPECT_TRUE(t4t->upcoming.adultHidden);
        t4t = on.GetSeriesDetail(transaction, "t4t", AdultVisibility::kInclude);
        EXPECT_EQ(t4t->upcoming.events.size(), 2u);
        EXPECT_NE(FindEvent(t4t->upcoming.events, oneAdultDate), nullptr);
        t4t = off.GetSeriesDetail(transaction, "t4t", AdultVisibility::kInclude);
        EXPECT_EQ(IdsOf(t4t->upcoming), std::vector<int64_t>{ plainDate });
        EXPECT_FALSE(t4t->upcoming.adultHidden);

        // The feed's calendar name never says an 18+ series' title.
        UpcomingQuery feed;
        feed.seriesId = ropeSeries;
        EXPECT_EQ(on.GetFeedFilterNames(transaction, feed),
                  std::vector<std::string>{ StringFromInt(ropeSeries) });
    });
}

}  // namespace
}  // namespace Events
