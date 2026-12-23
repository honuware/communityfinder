#include "business_logic/events/event_visibility.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/events/event_helper.h"
#include "db_schema/events.h"
#include "db_schema/freshness.h"
#include "db_schema/series.h"
#include "db_schema/venue_profiles.h"
#include "db_schema/venues.h"
#include "sql_util/table_helpers/events.h"
#include "sql_util/table_helpers/series.h"
#include "sql_util/table_helpers/venue_profiles.h"
#include "sql_util/table_helpers/venues.h"
#include "test/src/util/database_test_helper.h"
#include "util/types.h"

// EV7 — the one rule for where an event or a series may appear.
namespace Events {
namespace {

constexpr int64_t kNow = 1'800'000'000'000'000;
constexpr int64_t kUsPerHour = 3'600LL * 1'000'000LL;
constexpr EventPlace kPlaces[] = {
    EventPlace::kList, EventPlace::kOwnPage, EventPlace::kCalendarFeed,
    EventPlace::kNewsletter, EventPlace::kSitemap, EventPlace::kShareCard,
};
constexpr EventViewer kSignedOut{ false };
constexpr EventViewer kOptedIn{ true };

EventVisibilitySettings Settings(bool listed) {
    EventVisibilitySettings settings;
    settings.adultEventsListed = listed;
    settings.pastEventVisibleDays = 30;
    settings.nowUs = kNow;
    return settings;
}

EventFacts Upcoming(bool adult, std::string_view status = DbSchema::kEventsStatusApproved) {
    return { std::string(status), kNow + kUsPerDay, std::nullopt, adult };
}

TEST(EventVisibilityTest, ThePlaceAndTheViewerPickTheVisibility) {
    for (EventPlace place : kPlaces) {
        for (const EventViewer& viewer : { kSignedOut, kOptedIn }) {
            EXPECT_EQ(AdultVisibilityFor(place, viewer, Settings(false)), AdultVisibility::kHide)
                << "the switch is off, place " << static_cast<int>(place);
        }
    }
    const EventVisibilitySettings on = Settings(true);
    EXPECT_EQ(AdultVisibilityFor(EventPlace::kList, kSignedOut, on), AdultVisibility::kHide);
    EXPECT_EQ(AdultVisibilityFor(EventPlace::kList, kOptedIn, on), AdultVisibility::kInclude);
    EXPECT_EQ(AdultVisibilityFor(EventPlace::kOwnPage, kSignedOut, on), AdultVisibility::kGate);
    EXPECT_EQ(AdultVisibilityFor(EventPlace::kOwnPage, kOptedIn, on), AdultVisibility::kInclude);
    // Nobody is signed in to these, so the member's setting never counts.
    for (EventPlace place : { EventPlace::kCalendarFeed, EventPlace::kNewsletter,
                              EventPlace::kSitemap, EventPlace::kShareCard }) {
        EXPECT_EQ(AdultVisibilityFor(place, kSignedOut, on), AdultVisibility::kHide);
        EXPECT_EQ(AdultVisibilityFor(place, kOptedIn, on), AdultVisibility::kHide);
    }
    EventVisibilitySettings newsletter = on;
    newsletter.newsletterIncludesAdult = true;
    EXPECT_EQ(AdultVisibilityFor(EventPlace::kNewsletter, kSignedOut, newsletter),
              AdultVisibility::kInclude);
    newsletter.adultEventsListed = false;
    EXPECT_EQ(AdultVisibilityFor(EventPlace::kNewsletter, kSignedOut, newsletter),
              AdultVisibility::kHide);
}

// Every place, status, mark, viewer and switch.
TEST(EventVisibilityTest, EventMayAppearCoversEveryCombination) {
    for (bool listed : { false, true }) {
        const EventVisibilitySettings settings = Settings(listed);
        for (EventPlace place : kPlaces) {
            for (const EventViewer& viewer : { kSignedOut, kOptedIn }) {
                for (std::string_view status :
                     { DbSchema::kEventsStatusPending, DbSchema::kEventsStatusRejected }) {
                    EXPECT_FALSE(EventMayAppear(Upcoming(false, status), place, viewer, settings));
                    EXPECT_FALSE(EventMayAppear(Upcoming(true, status), place, viewer, settings));
                }
                for (std::string_view status :
                     { DbSchema::kEventsStatusApproved, DbSchema::kEventsStatusArchived }) {
                    EXPECT_TRUE(EventMayAppear(Upcoming(false, status), place, viewer, settings));
                    const bool adultShows = listed
                        && (place == EventPlace::kOwnPage
                            || (place == EventPlace::kList && viewer.showsAdultEvents));
                    EXPECT_EQ(EventMayAppear(Upcoming(true, status), place, viewer, settings),
                              adultShows)
                        << "place " << static_cast<int>(place) << ", listed " << listed;
                }
            }
        }
    }
}

TEST(EventVisibilityTest, PastEventsStayInsideTheWindowAndLeaveTheNewsletter) {
    const EventVisibilitySettings settings = Settings(true);
    EventFacts lastWeek{ std::string(DbSchema::kEventsStatusArchived), kNow - 7 * kUsPerDay,
                         std::nullopt, false };
    EventFacts lastYear = lastWeek;
    lastYear.startsAtUs = kNow - 300 * kUsPerDay;
    for (EventPlace place : kPlaces) {
        EXPECT_EQ(EventMayAppear(lastWeek, place, kSignedOut, settings),
                  place != EventPlace::kNewsletter);
        EXPECT_FALSE(EventMayAppear(lastYear, place, kSignedOut, settings));
    }
}

TEST(EventVisibilityTest, SeriesMayAppearFollowsTheSameRule) {
    for (bool listed : { false, true }) {
        const EventVisibilitySettings settings = Settings(listed);
        for (EventPlace place : kPlaces) {
            for (const EventViewer& viewer : { kSignedOut, kOptedIn }) {
                const bool adultShows = listed
                    && (place == EventPlace::kOwnPage
                        || (place == EventPlace::kList && viewer.showsAdultEvents));
                const std::string open(DbSchema::kFreshnessStatusOpen);
                EXPECT_TRUE(SeriesMayAppear({ open, false }, place, viewer, settings));
                EXPECT_EQ(SeriesMayAppear({ open, true }, place, viewer, settings), adultShows);
                for (std::string_view retired :
                     { DbSchema::kFreshnessStatusClosed, DbSchema::kFreshnessStatusMoved }) {
                    EXPECT_EQ(SeriesMayAppear({ std::string(retired), false }, place, viewer, settings),
                              place != EventPlace::kList && place != EventPlace::kNewsletter);
                }
            }
        }
    }
}

// The lists filter in SQL; the function decides one row at a time. They must
// agree for every status, mark, age, viewer and switch.
TEST(EventVisibilityTest, TheQueriesAgreeWithTheRule) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheQueriesAgreeWithTheRule", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        TableHelpers::Events events(databaseHelper);
        const int64_t nowUs =
            std::stoll(transaction.RunSqlStatementReturningOneValue("SELECT now_us()"));
        std::map<bool, int64_t> seriesIds;
        std::map<int64_t, SeriesFacts> seriesFacts;
        for (bool adult : { false, true }) {
            for (std::string_view status :
                 { DbSchema::kFreshnessStatusOpen, DbSchema::kFreshnessStatusClosed }) {
                const int64_t id = TableHelpers::Series(databaseHelper).AddSeries(transaction, {
                    { std::string(DbSchema::kSeriesTitle), "Series" },
                    { std::string(DbSchema::kSeriesSlug),
                      std::string(status) + (adult ? "-adult" : "-plain") },
                    { std::string(DbSchema::kSeriesStatus), std::string(status) },
                    { std::string(DbSchema::kSeriesAdult), adult ? "true" : "false" },
                });
                seriesFacts[id] = { std::string(status), adult };
                if (status == DbSchema::kFreshnessStatusOpen) seriesIds[adult] = id;
            }
        }
        std::map<int64_t, EventFacts> facts;
        for (int64_t startsAtUs : { nowUs + kUsPerDay, nowUs - 2 * kUsPerDay, nowUs - 60 * kUsPerDay }) {
            for (std::string_view status :
                 { DbSchema::kEventsStatusPending, DbSchema::kEventsStatusApproved,
                   DbSchema::kEventsStatusRejected, DbSchema::kEventsStatusArchived }) {
                for (bool own : { false, true }) {
                    for (int series : { -1, 0, 1 }) {
                        KeyValueTable values{
                            { std::string(DbSchema::kEventsTitle), "Event" },
                            { std::string(DbSchema::kEventsStartsAtUs), StringFromInt(startsAtUs) },
                            { std::string(DbSchema::kEventsStatus), std::string(status) },
                            { std::string(DbSchema::kEventsAdult), own ? "true" : "false" },
                        };
                        if (series >= 0) {
                            values[std::string(DbSchema::kEventsSeriesId)] =
                                StringFromInt(seriesIds[series == 1]);
                        }
                        facts[events.AddEvent(transaction, values)] = {
                            std::string(status), startsAtUs, std::nullopt, own || series == 1 };
                    }
                }
            }
        }

        for (bool listed : { false, true }) {
            EventHelper helper(databaseHelper, 30, listed);
            const EventVisibilitySettings settings = helper.VisibilitySettings(transaction);
            for (const EventViewer& viewer : { kSignedOut, kOptedIn }) {
                const AdultVisibility visibility =
                    AdultVisibilityFor(EventPlace::kList, viewer, settings);
                std::vector<int64_t> shown;
                for (const PublicEvent& event :
                     helper.GetUpcomingPublic(transaction, {}, visibility).events) {
                    shown.push_back(event.id);
                }
                PastQuery past;
                past.limit = kPastEventsMaxPageSize;
                for (const PublicEvent& event :
                     helper.GetPastPublic(transaction, past, visibility).events) {
                    shown.push_back(event.id);
                }
                for (const auto& [id, event] : facts) {
                    EXPECT_EQ(std::count(shown.begin(), shown.end(), id),
                              EventMayAppear(event, EventPlace::kList, viewer, settings) ? 1 : 0)
                        << event.status << " adult " << event.adult << " listed " << listed;
                    EXPECT_EQ(helper.GetEventDetail(transaction, id,
                                                    AdultVisibilityFor(EventPlace::kOwnPage, viewer,
                                                                       settings))->isPublic,
                              EventMayAppear(event, EventPlace::kOwnPage, viewer, settings));
                }
                std::vector<int64_t> index;
                for (const PublicSeries& series :
                     helper.GetActiveSeries(transaction, visibility).series) {
                    index.push_back(series.id);
                }
                for (const auto& [id, series] : seriesFacts) {
                    EXPECT_EQ(std::count(index.begin(), index.end(), id),
                              SeriesMayAppear(series, EventPlace::kList, viewer, settings) ? 1 : 0);
                }
            }
        }
    });
}

TEST(EventVisibilityTest, AVenueIsAdultByItsGuideProfile) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AVenueIsAdult", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        auto addVenue = [&](std::string_view name) {
            return TableHelpers::Venues(databaseHelper).AddVenue(
                transaction, { { std::string(DbSchema::kVenuesName), std::string(name) } });
        };
        auto addProfile = [&](int64_t venueId, std::string_view slug, bool adult) {
            TableHelpers::VenueProfiles(databaseHelper).AddProfile(transaction, {
                { std::string(DbSchema::kVenueProfilesVenueId), StringFromInt(venueId) },
                { std::string(DbSchema::kVenueProfilesSlug), std::string(slug) },
                { std::string(DbSchema::kVenueProfilesAdult), adult ? "true" : "false" } });
        };
        const int64_t adult = addVenue("Iron & Oak");
        const int64_t plain = addVenue("Driftwood Hall");
        const int64_t noProfile = addVenue("The Park");
        addProfile(adult, "iron-and-oak", true);
        addProfile(plain, "driftwood-hall", false);
        EXPECT_TRUE(IsAdultVenue(databaseHelper, transaction, adult));
        EXPECT_FALSE(IsAdultVenue(databaseHelper, transaction, plain));
        EXPECT_FALSE(IsAdultVenue(databaseHelper, transaction, noProfile));
        EXPECT_FALSE(IsAdultVenue(databaseHelper, transaction, std::nullopt));
    });
}

}  // namespace
}  // namespace Events
