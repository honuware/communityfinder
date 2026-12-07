#pragma once

#include <cstdint>
#include <string_view>

#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_access/transaction.h"
#include "sql_util/database_common.h"

// CM1 tests: one row of every kind of listing a report or claim can name, and
// a person to send them. Test-only (communityfinder_test_cases).
namespace ListingTest {

struct Listings {
    int64_t venueId = 0;
    int64_t organizationId = 0;
    int64_t placeId = 0;
    // An everyday service listing (is_health off).
    int64_t serviceListingId = 0;
    // A service listing with is_health set (CM1 pin-down 11).
    int64_t healthListingId = 0;
    int64_t guidePageId = 0;
    // The event is one date of this series, at the venue.
    int64_t seriesId = 0;
    int64_t eventId = 0;
};

Listings AddOneOfEach(Transaction& transaction, DatabaseHelper databaseHelper);

// A person with no password and an unconfirmed email; enough for an FK.
int64_t AddPerson(Transaction& transaction, DatabaseHelper databaseHelper, std::string_view email);

// A report row of `kind` about the listing in `targetColumn` ("" for a tip).
KeyValueTable MakeReport(std::string_view kind, std::string_view targetColumn, int64_t targetId);

}  // namespace ListingTest
