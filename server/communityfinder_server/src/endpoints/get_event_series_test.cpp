#include "get_event_series.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/auth/server_config.h"
#include "business_logic/events/event_gallery_helper.h"
#include "business_logic/events/event_helper.h"
#include "db_schema/event_gallery_photos.h"
#include "db_schema/freshness.h"
#include "db_schema/series.h"
#include "endpoints/events_endpoint_test_support.h"
#include "sql_util/table_helpers/photo_test_support.h"
#include "sql_util/table_helpers/series.h"

// EV1 §5.3 — GET /api/event_series and /api/event_series/<slug>, signed out.
namespace Endpoints {
namespace {

using namespace EventsEndpointTest;

int64_t AddClosedSeries(Transaction& transaction, DatabaseHelper databaseHelper) {
    return TableHelpers::Series(databaseHelper).AddSeries(transaction, {
        { std::string(DbSchema::kSeriesTitle), "Closed Night" },
        { std::string(DbSchema::kSeriesSlug), "closed-night" },
        { std::string(DbSchema::kSeriesStatus), std::string(DbSchema::kFreshnessStatusClosed) },
    });
}

std::vector<std::string> Strings(const Json::Value& array) {
    std::vector<std::string> strings;
    for (const Json::Value& value : array.GetArray()) {
        strings.push_back(value.Get<std::string>());
    }
    return strings;
}

TEST(GetEventSeriesTest, TheIndexListsActiveSeriesWithTheirOwnSlugs) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheIndexListsActiveSeriesWithTheirOwnSlugs", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        int64_t closed = AddClosedSeries(transaction, databaseHelper);

        crow::response resp = Request(helper, crow::HTTPMethod::Get, "/api/event_series");
        ASSERT_EQ(resp.code, 200) << resp.body;
        Json::Value body = Json::Value::FromText(resp.body);
        const Json::JsonArray& items = body["items"].GetArray();
        EXPECT_EQ(FindById(items, closed), nullptr);
        const Json::Value* t4t = FindById(items, world.t4t);
        ASSERT_NE(t4t, nullptr);
        EXPECT_EQ((*t4t)["slug"].Get<std::string>(), "t4t");
        EXPECT_EQ((*t4t)["status"].Get<std::string>(), DbSchema::kFreshnessStatusOpen);
        EXPECT_EQ(Strings((*t4t)["category_slugs"]), std::vector<std::string>{ "dance" });
        EXPECT_EQ(Strings((*t4t)["scene_tag_slugs"]), std::vector<std::string>{ "trans" });
    });
    Auth::ServerConfig::Shutdown();
}

TEST(GetEventSeriesTest, ASeriesPageCarriesItsApprovedUpcomingInstances) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ASeriesPageCarriesItsApprovedUpcomingInstances", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        int64_t tomorrow = NowUs(transaction) + Events::kUsPerDay;
        EventSpec approvedSpec{ "t4t-1", tomorrow };
        approvedSpec.seriesSlug = "t4t";
        EventSpec pendingSpec{ "t4t-2", tomorrow, "pending" };
        pendingSpec.seriesSlug = "t4t";
        int64_t approved = AddEvent(transaction, databaseHelper, world, approvedSpec);
        AddEvent(transaction, databaseHelper, world, pendingSpec);
        AddEvent(transaction, databaseHelper, world, { "unrelated", tomorrow });

        crow::response resp = Request(helper, crow::HTTPMethod::Get, "/api/event_series/t4t");
        ASSERT_EQ(resp.code, 200) << resp.body;
        Json::Value body = Json::Value::FromText(resp.body);
        EXPECT_EQ(body["series"]["id"].Get<int64_t>(), world.t4t);
        EXPECT_EQ(body["series"]["title"].Get<std::string>(), "T4T");
        EXPECT_EQ(Strings(body["series"]["category_slugs"]), std::vector<std::string>{ "dance" });
        const Json::JsonArray& upcoming = body["upcoming"].GetArray();
        ASSERT_EQ(IdsOf(upcoming), std::vector<int64_t>{ approved });
        // Each instance carries the series' slugs it inherits.
        EXPECT_EQ(Strings(upcoming[0]["category_slugs"]), std::vector<std::string>{ "dance" });
        EXPECT_EQ(upcoming[0]["series_slug"].Get<std::string>(), "t4t");
    });
    Auth::ServerConfig::Shutdown();
}

// CM3 — a series page carries its photo, video and gallery; the index carries
// the photo and video; an instance without its own shows the series' photo.
TEST(GetEventSeriesTest, ASeriesCarriesItsPhotoVideoAndGallery) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ASeriesCarriesItsPhotoVideoAndGallery", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, databaseHelper);
        EventSpec instanceSpec{ "t4t-1", NowUs(transaction) + Events::kUsPerDay };
        instanceSpec.seriesSlug = "t4t";
        int64_t instance = AddEvent(transaction, databaseHelper, world, instanceSpec);
        TableHelpers::Series(databaseHelper).UpdateSeries(transaction, world.t4t, {
            { std::string(DbSchema::kSeriesVideoUrl), "https://vimeo.com/76979871" } });
        TableHelpers::PhotoTest::AttachTestPhoto(transaction, databaseHelper, DbSchema::kSeriesTable, world.t4t);
        Events::NewGalleryPhoto photo;
        photo.seriesId = world.t4t;
        photo.altText = "The dance floor";
        photo.consentConfirmed = true;
        int64_t galleryId = Events::EventGalleryHelper(databaseHelper).AddGalleryPhoto(transaction, photo, 1, 12).id;
        TableHelpers::PhotoTest::AttachTestPhoto(
            transaction, databaseHelper, DbSchema::kEventGalleryPhotosTable, galleryId);

        crow::response resp = Request(helper, crow::HTTPMethod::Get, "/api/event_series/t4t");
        ASSERT_EQ(resp.code, 200) << resp.body;
        Json::Value body = Json::Value::FromText(resp.body);
        EXPECT_EQ(body["series"]["photo"]["table"].Get<std::string>(), DbSchema::kSeriesTable);
        EXPECT_EQ(body["series"]["video"]["provider"].Get<std::string>(), "vimeo");
        EXPECT_EQ(body["series"]["video"]["id"].Get<std::string>(), "76979871");
        EXPECT_EQ(IdsOf(body["gallery"].GetArray()), std::vector<int64_t>{ galleryId });
        const Json::Value* upcoming = FindById(body["upcoming"].GetArray(), instance);
        ASSERT_NE(upcoming, nullptr);
        EXPECT_EQ((*upcoming)["photo"]["id"].Get<int64_t>(), world.t4t);
        EXPECT_EQ((*upcoming)["video"]["id"].Get<std::string>(), "76979871");

        crow::response index = Request(helper, crow::HTTPMethod::Get, "/api/event_series");
        ASSERT_EQ(index.code, 200) << index.body;
        Json::Value indexBody = Json::Value::FromText(index.body);
        const Json::Value* t4t = FindById(indexBody["items"].GetArray(), world.t4t);
        ASSERT_NE(t4t, nullptr);
        EXPECT_EQ((*t4t)["photo"]["table"].Get<std::string>(), DbSchema::kSeriesTable);
        EXPECT_EQ((*t4t)["video"]["provider"].Get<std::string>(), "vimeo");
    });
    Auth::ServerConfig::Shutdown();
}

TEST(GetEventSeriesTest, AClosedSeriesKeepsItsPageAndUnknownSlugsAre404) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AClosedSeriesKeepsItsPageAndUnknownSlugsAre404", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        AddClosedSeries(transaction, databaseHelper);

        crow::response closed = Request(helper, crow::HTTPMethod::Get, "/api/event_series/closed-night");
        ASSERT_EQ(closed.code, 200) << closed.body;
        Json::Value body = Json::Value::FromText(closed.body);
        EXPECT_EQ(body["series"]["status"].Get<std::string>(), DbSchema::kFreshnessStatusClosed);
        EXPECT_TRUE(body["upcoming"].GetArray().empty());

        EXPECT_EQ(Request(helper, crow::HTTPMethod::Get, "/api/event_series/no-such-series").code,
                  404);
    });
    Auth::ServerConfig::Shutdown();
}

TEST(GetEventSeriesTest, AnAdultSeriesLeavesTheIndexAndItsPageIsGated) {
    Auth::ServerConfig::Shutdown();
    Auth::ServerConfig::InitializeTestMode();
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AnAdultSeriesLeavesTheIndexAndItsPageIsGated", [&](Transaction& transaction) {
        EndpointTestHelper helper(transaction, testDb);
        DatabaseHelper db = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, db);
        const int64_t nowUs = NowUs(transaction);

        const int64_t date = AddEvent(transaction, db, world, {
            .externalKey = "date", .startsAtUs = nowUs + Events::kUsPerDay, .seriesSlug = "t4t" });
        auto get = [&](const std::string& url) { return Request(helper, crow::HTTPMethod::Get, url); };

        // One 18+ date in a series that isn't: its page leaves it out and says so.
        MarkAdult(transaction, db, date);
        ListAdultEvents(transaction, helper, true);
        const Json::Value plainSeries = Json::Value::FromText(get("/api/event_series/t4t").body);
        EXPECT_TRUE(plainSeries["upcoming"].GetArray().empty());
        EXPECT_TRUE(plainSeries["adult_hidden"].Get<bool>());

        TableHelpers::Series(db).UpdateSeries(transaction, world.t4t, {
            { std::string(DbSchema::kSeriesAdult), "true" } });
        for (bool listed : { false, true }) {
            ListAdultEvents(transaction, helper, listed);
            crow::response index = get("/api/event_series");
            ASSERT_EQ(index.code, 200);
            EXPECT_EQ(index.get_header_value("Cache-Control"), "private, no-cache");
            const Json::Value body = Json::Value::FromText(index.body);
            EXPECT_TRUE(body["items"].GetArray().empty());
            EXPECT_EQ(body["adult_hidden"].Get<bool>(), listed);
        }
        crow::response page = get("/api/event_series/t4t");
        ASSERT_EQ(page.code, 200) << page.body;
        EXPECT_EQ(page.get_header_value("Cache-Control"), "private, no-cache");
        Json::Value body = Json::Value::FromText(page.body);
        EXPECT_TRUE(body["gated"].Get<bool>());
        EXPECT_FALSE(body["adult_hidden"].Get<bool>());
        EXPECT_TRUE(body["series"]["adult"].Get<bool>());
        EXPECT_EQ(IdsOf(body["upcoming"].GetArray()), std::vector<int64_t>{ date });

        ListAdultEvents(transaction, helper, false);
        crow::response gone = get("/api/event_series/t4t");
        EXPECT_EQ(gone.code, 404);
        // The same address can answer a curator, or a later visit.
        EXPECT_EQ(gone.get_header_value("Cache-Control"), "private, no-cache");
        SignIn(transaction, testDb, helper, "curator@example.com", true);
        crow::response preview = get("/api/event_series/t4t");
        ASSERT_EQ(preview.code, 200) << preview.body;
        EXPECT_FALSE(Json::Value::FromText(preview.body)["gated"].Get<bool>());
    });
    Auth::ServerConfig::Shutdown();
}

}  // namespace
}  // namespace Endpoints
