// AD1: CommunityFinder's reviewed public routes. honuware's route census
// (RouteCensusTest.EverySignedOutRouteIsRefusedUnlessPublic, which runs in this
// executable over every route it serves, the app's too) sends each route signed
// out and fails on anything but 401 unless it is listed here or in honuware's
// own list. So a new endpoint is private until someone adds it here, with the
// reason a visitor who isn't signed in may reach it.

#include <set>
#include <string>

#include <gtest/gtest.h>

#include "endpoints/route_census.h"

namespace {

const RouteCensus::PublicRouteRegistrar g_communityFinderPublicRoutes({
    // The events pages (EV1, EV2), browsed before signing in. A curator's
    // preview of an event that isn't approved is checked inside the endpoint.
    { "GET", "/api/events/upcoming", "The events list and calendar." },
    { "GET", "/api/events/past", "The past events archive (EV4 §10)." },
    { "GET", "/api/events/settings", "How far back the past events archive reaches, for the public pages." },
    { "GET", "/api/events/<int>", "One event's page: approved events only, unless a curator previews." },
    { "GET", "/api/events/<int>/ical", "Add one approved event to a calendar." },
    { "GET", "/api/events/feed.ics", "A calendar app's subscription to the events, by filter." },
    { "GET", "/api/event_series", "The series list." },
    { "GET", "/api/event_series/<string>", "One series' page." },
    // Whether the submit form is open (EV3 OQ10), shown before signing in.
    { "GET", "/api/event_submissions/status", "Whether submissions are paused, for the submit page." },

    // The guide (GD3): published pages and listings only.
    { "GET", "/api/guide/venues", "The guide's venues." },
    { "GET", "/api/guide/venues/<string>", "One venue's guide page." },
    { "GET", "/api/guide/orgs", "The guide's organizations." },
    { "GET", "/api/guide/orgs/<string>", "One organization's guide page." },
    { "GET", "/api/guide/places", "The guide's places." },
    { "GET", "/api/guide/places/<string>", "One place's guide page." },
    { "GET", "/api/guide/services", "The guide's health and everyday services." },
    { "GET", "/api/guide/scenes", "The guide's scenes." },
    { "GET", "/api/guide/scenes/<string>", "One scene's guide page." },
    { "GET", "/api/guide/neighborhoods", "The guide's neighborhoods." },
    { "GET", "/api/guide/neighborhoods/<string>", "One neighborhood's rundown." },
    { "GET", "/api/guide/pages", "The guide's published articles." },
    { "GET", "/api/guide/pages/<string>", "One published article; a draft is a curator's preview only." },
    { "GET", "/api/guide/graveyard", "The guide's closed places." },

    // Feedback a visitor may send without an account (CM1, CM3), each with its
    // own honeypot and rate limit.
    { "POST", "/api/listing_reports", "Report a problem with a listing, or send a tip, signed out (CM1)." },
    { "GET", "/api/listing_reports/policy", "What a report may say and how often, for the report form." },
    { "POST", "/api/photo_removal_requests", "Ask for a photo to be taken down (CM3 §12.3)." },
});

// Each entry names a method, an address and a reason, once. Most are under
// /api/; honuware's /robots.txt and /sitemap.xml (honuware a3fd7ef) are at
// the site's root.
TEST(CommunityFinderPublicRoutesTest, EachEntryIsWellFormed) {
    std::set<std::string> seen;
    for (const auto& route : RouteCensus::PublicRoutes()) {
        const std::string name = route.method + " " + route.rule;
        EXPECT_TRUE(seen.insert(name).second) << "listed twice: " << name;
        EXPECT_EQ(route.rule.rfind('/', 0), 0u) << name;
        EXPECT_FALSE(route.reason.empty()) << name;
    }
    EXPECT_TRUE(seen.count("GET /sitemap.xml"));
    EXPECT_TRUE(seen.count("GET /api/events/upcoming"));
    EXPECT_TRUE(seen.count("POST /api/photo_removal_requests"));
}

}  // namespace
