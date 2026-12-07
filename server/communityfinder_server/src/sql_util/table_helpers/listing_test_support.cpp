#include "listing_test_support.h"

#include <string>

#include "db_schema/events.h"
#include "db_schema/guide_pages.h"
#include "db_schema/listing_reports.h"
#include "db_schema/organizations.h"
#include "db_schema/places.h"
#include "db_schema/series.h"
#include "db_schema/service_listings.h"
#include "db_schema/venues.h"
#include "events.h"
#include "guide_pages.h"
#include "organizations.h"
#include "places.h"
#include "series.h"
#include "service_listings.h"
#include "sql_util/table_helpers/people.h"
#include "util/types.h"
#include "venues.h"

namespace ListingTest {

Listings AddOneOfEach(Transaction& transaction, DatabaseHelper databaseHelper) {
    Listings listings;
    listings.venueId = TableHelpers::Venues(databaseHelper).AddVenue(transaction, {
        { std::string(DbSchema::kVenuesName), "The Cuff" },
    });
    listings.organizationId = TableHelpers::Organizations(databaseHelper).AddOrganization(transaction, {
        { std::string(DbSchema::kOrganizationsName), "Rain City League" },
        { std::string(DbSchema::kOrganizationsSlug), "rain-city-league" },
        { std::string(DbSchema::kOrganizationsOrgKind),
          std::string(DbSchema::kOrganizationsOrgKindSportsLeague) },
    });
    listings.placeId = TableHelpers::Places(databaseHelper).AddPlace(transaction, {
        { std::string(DbSchema::kPlacesName), "Denny Blaine" },
        { std::string(DbSchema::kPlacesSlug), "denny-blaine" },
        { std::string(DbSchema::kPlacesPlaceKind),
          std::string(DbSchema::kPlacesPlaceKindParkBeach) },
    });
    TableHelpers::ServiceListings serviceListings(databaseHelper);
    listings.serviceListingId = serviceListings.AddServiceListing(transaction, {
        { std::string(DbSchema::kServiceListingsName), "Corner Barber" },
        { std::string(DbSchema::kServiceListingsSlug), "corner-barber" },
        { std::string(DbSchema::kServiceListingsServiceKind),
          std::string(DbSchema::kServiceListingsServiceKindEverydayService) },
        // is_health defaults TRUE (a new listing is treated as health care
        // until a curator says otherwise), so an everyday one says so.
        { std::string(DbSchema::kServiceListingsIsHealth), "false" },
    });
    listings.healthListingId = serviceListings.AddServiceListing(transaction, {
        { std::string(DbSchema::kServiceListingsName), "Testing Clinic" },
        { std::string(DbSchema::kServiceListingsSlug), "testing-clinic" },
        { std::string(DbSchema::kServiceListingsServiceKind),
          std::string(DbSchema::kServiceListingsServiceKindStiTesting) },
        { std::string(DbSchema::kServiceListingsIsHealth), "true" },
    });
    listings.guidePageId = TableHelpers::GuidePages(databaseHelper).AddPage(transaction, {
        { std::string(DbSchema::kGuidePagesTitle), "Bears" },
        { std::string(DbSchema::kGuidePagesSlug), "bears" },
        { std::string(DbSchema::kGuidePagesSection),
          std::string(DbSchema::kGuidePagesSectionScenes) },
    });
    listings.seriesId = TableHelpers::Series(databaseHelper).AddSeries(transaction, {
        { std::string(DbSchema::kSeriesTitle), "Board Game Night" },
        { std::string(DbSchema::kSeriesSlug), "board-game-night" },
    });
    listings.eventId = TableHelpers::Events(databaseHelper).AddEvent(transaction, {
        { std::string(DbSchema::kEventsTitle), "Board Game Night" },
        { std::string(DbSchema::kEventsStartsAtUs), "1800000000000000" },
        { std::string(DbSchema::kEventsSeriesId), StringFromInt(listings.seriesId) },
        { std::string(DbSchema::kEventsVenueId), StringFromInt(listings.venueId) },
    });
    return listings;
}

int64_t AddPerson(Transaction& transaction, DatabaseHelper databaseHelper, std::string_view email) {
    return TableHelpers::People(databaseHelper)
        .AddPerson(transaction, email, "Riley", "Reporter", "not-a-real-hash");
}

KeyValueTable MakeReport(std::string_view kind, std::string_view targetColumn, int64_t targetId) {
    KeyValueTable values = {
        { std::string(DbSchema::kListingReportsKind), std::string(kind) },
        { std::string(DbSchema::kListingReportsMessage), "It closed last month." },
        { std::string(DbSchema::kListingReportsPagePath), "/guide" },
        { std::string(DbSchema::kListingReportsPageTitle), "Guide" },
    };
    if (!targetColumn.empty()) {
        values[std::string(targetColumn)] = StringFromInt(targetId);
    }
    return values;
}

}  // namespace ListingTest
