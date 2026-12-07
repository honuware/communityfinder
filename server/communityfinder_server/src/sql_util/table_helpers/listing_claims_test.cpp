#include "listing_claims.h"

#include <set>
#include <string>

#include <gtest/gtest.h>

#include "db_schema/listing_claims.h"
#include "listing_test_support.h"
#include "sql_util/table_helpers/people.h"
#include "test/src/util/database_test_helper.h"
#include "util/types.h"
#include "venues.h"

// CM1 §1.5 and §2.2 — the listing_claims rules the database holds, and the
// table helper's reads and guarded writes.
namespace TableHelpers {
namespace {

using DbSchema::kListingClaimsOrganizationId;
using DbSchema::kListingClaimsSeriesId;
using DbSchema::kListingClaimsServiceListingId;
using DbSchema::kListingClaimsVenueId;

constexpr FeedbackDomains kEventsOnly{ true, false };
constexpr FeedbackDomains kGuideOnly{ false, true };
constexpr FeedbackDomains kBoth{ true, true };

std::string Field(const KeyValueTable& row, std::string_view column) {
    return row.at(std::string(column));
}

std::set<int64_t> Ids(const KeyValueTableArray& rows) {
    std::set<int64_t> ids;
    for (const KeyValueTable& row : rows) {
        ids.insert(std::stoll(Field(row, DbSchema::kListingClaimsId)));
    }
    return ids;
}

KeyValueTable MakeClaim(int64_t personId, std::string_view targetColumn, int64_t targetId) {
    KeyValueTable values = {
        { std::string(DbSchema::kListingClaimsPersonId), StringFromInt(personId) },
        { std::string(DbSchema::kListingClaimsRelationship),
          std::string(DbSchema::kListingClaimsRelationshipOwner) },
        { std::string(DbSchema::kListingClaimsHowToVerify), "My email is at the bar's domain." },
    };
    if (!targetColumn.empty()) {
        values[std::string(targetColumn)] = StringFromInt(targetId);
    }
    return values;
}

// --- §1.5: what the database refuses ------------------------------------------

TEST(ListingClaimsTest, InsertsAClaimWithItsDefaults) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("InsertsAClaimWithItsDefaults", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        ListingClaims claims(databaseHelper);

        const int64_t id = claims.Insert(transaction, MakeClaim(owner, kListingClaimsVenueId, listings.venueId));
        EXPECT_GT(id, 0);
        KeyValueTable row = claims.GetById(transaction, id);
        ASSERT_FALSE(row.empty());
        EXPECT_EQ(Field(row, DbSchema::kListingClaimsStatus), "pending");
        EXPECT_EQ(Field(row, DbSchema::kListingClaimsRelationship), "owner");
        EXPECT_EQ(Field(row, kListingClaimsVenueId), StringFromInt(listings.venueId));
        EXPECT_EQ(Field(row, DbSchema::kListingClaimsReviewedUs), "");
        EXPECT_TRUE(claims.GetById(transaction, id + 1000).empty());
    });
}

// ClaimNeedsExactlyOneTarget: each of the four claimable kinds alone is fine.
TEST(ListingClaimsTest, EachClaimableTypeIsAccepted) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("EachClaimableTypeIsAccepted", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        ListingClaims claims(databaseHelper);
        const std::pair<std::string_view, int64_t> targets[] = {
            { kListingClaimsVenueId, listings.venueId },
            { kListingClaimsOrganizationId, listings.organizationId },
            { kListingClaimsServiceListingId, listings.serviceListingId },
            { kListingClaimsSeriesId, listings.seriesId },
        };
        for (const auto& [column, id] : targets) {
            EXPECT_GT(claims.Insert(transaction, MakeClaim(owner, column, id)), 0) << column;
        }
    });
}

TEST(ListingClaimsTest, AClaimWithoutATargetIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AClaimWithoutATargetIsRefused", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        EXPECT_THROW(ListingClaims(databaseHelper).Insert(transaction, MakeClaim(owner, "", 0)),
                     std::exception);
    });
}

TEST(ListingClaimsTest, AClaimWithTwoTargetsIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AClaimWithTwoTargetsIsRefused", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        KeyValueTable values = MakeClaim(owner, kListingClaimsOrganizationId, listings.organizationId);
        values[std::string(kListingClaimsSeriesId)] = StringFromInt(listings.seriesId);
        EXPECT_THROW(ListingClaims(databaseHelper).Insert(transaction, values), std::exception);
    });
}

TEST(ListingClaimsTest, UnknownRelationshipIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("UnknownRelationshipIsRefused", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        KeyValueTable values = MakeClaim(owner, kListingClaimsVenueId, listings.venueId);
        values[std::string(DbSchema::kListingClaimsRelationship)] = "fan";
        EXPECT_THROW(ListingClaims(databaseHelper).Insert(transaction, values), std::exception);
    });
}

TEST(ListingClaimsTest, UnknownStatusIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("UnknownStatusIsRefused", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        KeyValueTable values = MakeClaim(owner, kListingClaimsVenueId, listings.venueId);
        values[std::string(DbSchema::kListingClaimsStatus)] = "probably";
        EXPECT_THROW(ListingClaims(databaseHelper).Insert(transaction, values), std::exception);
    });
}

// OneLiveClaimPerPersonPerListing. The partial unique indexes exist only where
// CreateAppTables runs, so the test creates them in its own transaction (rolled
// back with it). A rejected claim doesn't count; another person, or another
// listing, is a different claim.
TEST(ListingClaimsTest, OneLiveClaimPerPersonPerListing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OneLiveClaimPerPersonPerListing", [&](Transaction& transaction) {
        DbSchema::CreateListingClaimsIndexes(transaction);
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        const int64_t partner = ListingTest::AddPerson(transaction, databaseHelper, "partner@example.com");
        ListingClaims claims(databaseHelper);

        const int64_t rejected = claims.Insert(transaction, MakeClaim(owner, kListingClaimsVenueId, listings.venueId));
        ASSERT_TRUE(claims.Decide(transaction, rejected, "pending", "rejected", 0, "No match."));
        EXPECT_GT(claims.Insert(transaction, MakeClaim(owner, kListingClaimsVenueId, listings.venueId)), 0);
        EXPECT_GT(claims.Insert(transaction, MakeClaim(partner, kListingClaimsVenueId, listings.venueId)), 0);
        EXPECT_GT(claims.Insert(transaction, MakeClaim(owner, kListingClaimsSeriesId, listings.seriesId)), 0);

        EXPECT_THROW(claims.Insert(transaction, MakeClaim(owner, kListingClaimsVenueId, listings.venueId)),
                     std::exception);
    });
}

TEST(ListingClaimsTest, DeletingAListingDeletesItsClaims) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DeletingAListingDeletesItsClaims", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        ListingClaims claims(databaseHelper);
        const int64_t onVenue = claims.Insert(transaction, MakeClaim(owner, kListingClaimsVenueId, listings.venueId));
        const int64_t onOrganization = claims.Insert(transaction,
            MakeClaim(owner, kListingClaimsOrganizationId, listings.organizationId));

        Venues(databaseHelper).DeleteVenue(transaction, listings.venueId);
        EXPECT_TRUE(claims.GetById(transaction, onVenue).empty());
        EXPECT_FALSE(claims.GetById(transaction, onOrganization).empty());
    });
}

TEST(ListingClaimsTest, DeletingAPersonDeletesTheirClaims) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DeletingAPersonDeletesTheirClaims", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        const int64_t partner = ListingTest::AddPerson(transaction, databaseHelper, "partner@example.com");
        ListingClaims claims(databaseHelper);
        const int64_t theirs = claims.Insert(transaction, MakeClaim(owner, kListingClaimsVenueId, listings.venueId));
        const int64_t partners = claims.Insert(transaction, MakeClaim(partner, kListingClaimsVenueId, listings.venueId));

        People(databaseHelper).DeletePerson(transaction, owner);
        EXPECT_TRUE(claims.GetById(transaction, theirs).empty());
        EXPECT_FALSE(claims.GetById(transaction, partners).empty());
    });
}

// --- §2.2: the helper ---------------------------------------------------------

// The one CM2 calls: only an approved claim counts, and only on that listing.
TEST(ListingClaimsTest, HasApprovedClaimOnlyForAnApprovedClaimOnThatListing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("HasApprovedClaimOnlyForAnApprovedClaim", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        ListingClaims claims(databaseHelper);
        const ListingTargetRef venue{ ListingTargetType::kVenue, listings.venueId };
        const ListingTargetRef series{ ListingTargetType::kSeries, listings.seriesId };
        const ListingTargetRef organization{ ListingTargetType::kOrganization, listings.organizationId };
        const ListingTargetRef service{ ListingTargetType::kServiceListing, listings.serviceListingId };

        const int64_t onVenue = claims.Insert(transaction, MakeClaim(owner, kListingClaimsVenueId, listings.venueId));
        EXPECT_FALSE(claims.HasApprovedClaim(transaction, owner, venue));  // pending
        ASSERT_TRUE(claims.Decide(transaction, onVenue, "pending", "approved", 0, "Domain email."));
        EXPECT_TRUE(claims.HasApprovedClaim(transaction, owner, venue));
        ASSERT_TRUE(claims.Decide(transaction, onVenue, "approved", "revoked", 0, "Sold the bar."));
        EXPECT_FALSE(claims.HasApprovedClaim(transaction, owner, venue));

        const int64_t onOrganization = claims.Insert(transaction,
            MakeClaim(owner, kListingClaimsOrganizationId, listings.organizationId));
        ASSERT_TRUE(claims.Decide(transaction, onOrganization, "pending", "rejected", 0, "No."));
        EXPECT_FALSE(claims.HasApprovedClaim(transaction, owner, organization));

        // A series claim is found for the series itself.
        const int64_t onSeries = claims.Insert(transaction, MakeClaim(owner, kListingClaimsSeriesId, listings.seriesId));
        ASSERT_TRUE(claims.Decide(transaction, onSeries, "pending", "approved", 0, "Posted our code."));
        EXPECT_TRUE(claims.HasApprovedClaim(transaction, owner, series));
        EXPECT_FALSE(claims.HasApprovedClaim(transaction, owner, service));
        EXPECT_FALSE(claims.HasApprovedClaim(transaction, owner + 1000, series));
        // A type that can't be claimed is never claimed.
        EXPECT_FALSE(claims.HasApprovedClaim(
            transaction, owner, ListingTargetRef{ ListingTargetType::kPlace, listings.placeId }));
        EXPECT_FALSE(claims.HasApprovedClaim(
            transaction, owner, ListingTargetRef{ ListingTargetType::kEvent, listings.eventId }));
    });
}

TEST(ListingClaimsTest, ListsForThePersonNewestFirstAndTheirApprovedOnes) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ListsForThePerson", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        const int64_t partner = ListingTest::AddPerson(transaction, databaseHelper, "partner@example.com");
        ListingClaims claims(databaseHelper);
        auto add = [&](int64_t personId, std::string_view column, int64_t id, std::string_view createdUs) {
            KeyValueTable values = MakeClaim(personId, column, id);
            values[std::string(DbSchema::kListingClaimsCreatedUs)] = std::string(createdUs);
            return claims.Insert(transaction, values);
        };
        const int64_t older = add(owner, kListingClaimsVenueId, listings.venueId, "1000");
        const int64_t newer = add(owner, kListingClaimsSeriesId, listings.seriesId, "2000");
        add(partner, kListingClaimsVenueId, listings.venueId, "3000");
        ASSERT_TRUE(claims.Decide(transaction, older, "pending", "approved", 0, ""));

        KeyValueTableArray rows = claims.ListForPerson(transaction, owner);
        ASSERT_EQ(rows.size(), 2u);
        EXPECT_EQ(Field(rows[0], DbSchema::kListingClaimsId), StringFromInt(newer));
        EXPECT_EQ(Field(rows[1], DbSchema::kListingClaimsId), StringFromInt(older));
        EXPECT_EQ(Ids(claims.ListApprovedForPerson(transaction, owner)), (std::set<int64_t>{ older }));
    });
}

// Pin-down 10: series to manage_events, organizations and service listings to
// manage_guide, venues to either.
TEST(ListingClaimsTest, TheQueueKeepsEachCuratorToTheirDomain) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheClaimQueueKeepsEachCuratorToTheirDomain", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        ListingClaims claims(databaseHelper);
        auto add = [&](std::string_view column, int64_t id, std::string_view createdUs) {
            KeyValueTable values = MakeClaim(owner, column, id);
            values[std::string(DbSchema::kListingClaimsCreatedUs)] = std::string(createdUs);
            return claims.Insert(transaction, values);
        };
        const int64_t venue = add(kListingClaimsVenueId, listings.venueId, "1000");
        const int64_t series = add(kListingClaimsSeriesId, listings.seriesId, "2000");
        const int64_t organization = add(kListingClaimsOrganizationId, listings.organizationId, "3000");
        const int64_t service = add(kListingClaimsServiceListingId, listings.serviceListingId, "4000");
        ASSERT_TRUE(claims.Decide(transaction, organization, "pending", "approved", 0, ""));

        EXPECT_EQ(Ids(claims.ListForQueue(transaction, "", kEventsOnly)),
                  (std::set<int64_t>{ venue, series }));
        EXPECT_EQ(Ids(claims.ListForQueue(transaction, "", kGuideOnly)),
                  (std::set<int64_t>{ venue, organization, service }));
        EXPECT_EQ(Ids(claims.ListForQueue(transaction, "pending", kBoth)),
                  (std::set<int64_t>{ venue, series, service }));
        EXPECT_TRUE(claims.ListForQueue(transaction, "", FeedbackDomains{}).empty());

        EXPECT_EQ(claims.CountPending(transaction, kEventsOnly), 2);
        EXPECT_EQ(claims.CountPending(transaction, kGuideOnly), 2);
        EXPECT_EQ(claims.CountPending(transaction, kBoth), 3);

        // The workers' emails: pending ones in the window, oldest first.
        KeyValueTableArray window = claims.ListPendingSince(transaction, 1000, 4000, kBoth);
        ASSERT_EQ(window.size(), 2u);
        EXPECT_EQ(Field(window[0], DbSchema::kListingClaimsId), StringFromInt(series));
        EXPECT_EQ(Field(window[1], DbSchema::kListingClaimsId), StringFromInt(service));
    });
}

TEST(ListingClaimsTest, OnlyTheClaimantEditsAPendingClaim) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OnlyTheClaimantEditsAPendingClaim", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        const int64_t other = ListingTest::AddPerson(transaction, databaseHelper, "other@example.com");
        ListingClaims claims(databaseHelper);
        const int64_t id = claims.Insert(transaction, MakeClaim(owner, kListingClaimsVenueId, listings.venueId));

        EXPECT_FALSE(claims.UpdatePending(transaction, id, other, "manager", "Ask me."));
        ASSERT_TRUE(claims.UpdatePending(transaction, id, owner, "manager", "Message the bar's account."));
        KeyValueTable row = claims.GetById(transaction, id);
        EXPECT_EQ(Field(row, DbSchema::kListingClaimsRelationship), "manager");
        EXPECT_EQ(Field(row, DbSchema::kListingClaimsHowToVerify), "Message the bar's account.");

        ASSERT_TRUE(claims.Decide(transaction, id, "pending", "approved", 0, ""));
        EXPECT_FALSE(claims.UpdatePending(transaction, id, owner, "staff", ""));
    });
}

// Withdrawing a pending claim or letting go of an approved one deletes it; a
// rejected or revoked one stays, with the curator's note.
TEST(ListingClaimsTest, TheClaimantDeletesAPendingOrApprovedClaimOnly) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheClaimantDeletesAPendingOrApprovedClaim", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        const int64_t other = ListingTest::AddPerson(transaction, databaseHelper, "other@example.com");
        ListingClaims claims(databaseHelper);
        const int64_t pending = claims.Insert(transaction, MakeClaim(owner, kListingClaimsVenueId, listings.venueId));
        const int64_t approved = claims.Insert(transaction,
            MakeClaim(owner, kListingClaimsOrganizationId, listings.organizationId));
        const int64_t rejected = claims.Insert(transaction, MakeClaim(owner, kListingClaimsSeriesId, listings.seriesId));
        ASSERT_TRUE(claims.Decide(transaction, approved, "pending", "approved", 0, ""));
        ASSERT_TRUE(claims.Decide(transaction, rejected, "pending", "rejected", 0, "No match."));

        EXPECT_FALSE(claims.DeleteOwn(transaction, pending, other));
        EXPECT_TRUE(claims.DeleteOwn(transaction, pending, owner));
        EXPECT_TRUE(claims.DeleteOwn(transaction, approved, owner));
        EXPECT_FALSE(claims.DeleteOwn(transaction, rejected, owner));
        EXPECT_TRUE(claims.GetById(transaction, pending).empty());
        EXPECT_TRUE(claims.GetById(transaction, approved).empty());
        EXPECT_FALSE(claims.GetById(transaction, rejected).empty());
    });
}

TEST(ListingClaimsTest, DecideMovesFromTheNamedStatusOnly) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DecideMovesFromTheNamedStatusOnly", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t owner = ListingTest::AddPerson(transaction, databaseHelper, "owner@example.com");
        const int64_t curator = ListingTest::AddPerson(transaction, databaseHelper, "cass@example.com");
        ListingClaims claims(databaseHelper);
        const int64_t id = claims.Insert(transaction, MakeClaim(owner, kListingClaimsVenueId, listings.venueId));

        EXPECT_FALSE(claims.Decide(transaction, id, "approved", "revoked", curator, ""));
        ASSERT_TRUE(claims.Decide(transaction, id, "pending", "approved", curator, "Domain email."));
        KeyValueTable row = claims.GetById(transaction, id);
        EXPECT_EQ(Field(row, DbSchema::kListingClaimsStatus), "approved");
        EXPECT_EQ(Field(row, DbSchema::kListingClaimsReviewedByPersonId), StringFromInt(curator));
        EXPECT_NE(Field(row, DbSchema::kListingClaimsReviewedUs), "");
        EXPECT_EQ(Field(row, DbSchema::kListingClaimsReviewNotes), "Domain email.");
        // A second curator deciding the same pending claim gets false.
        EXPECT_FALSE(claims.Decide(transaction, id, "pending", "rejected", curator, ""));
    });
}

}  // namespace
}  // namespace TableHelpers
