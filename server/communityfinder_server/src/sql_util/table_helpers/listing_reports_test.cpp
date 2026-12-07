#include "listing_reports.h"

#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "db_schema/listing_reports.h"
#include "listing_test_support.h"
#include "sql_util/table_helpers/people.h"
#include "test/src/util/database_test_helper.h"
#include "util/types.h"
#include "venues.h"

// CM1 §1.5 and §2.1 — the listing_reports rules the database holds, and the
// table helper's reads and guarded writes.
namespace TableHelpers {
namespace {

using DbSchema::kListingReportsEventId;
using DbSchema::kListingReportsGuidePageId;
using DbSchema::kListingReportsOrganizationId;
using DbSchema::kListingReportsPlaceId;
using DbSchema::kListingReportsSeriesId;
using DbSchema::kListingReportsServiceListingId;
using DbSchema::kListingReportsVenueId;

constexpr FeedbackDomains kEventsOnly{ true, false };
constexpr FeedbackDomains kGuideOnly{ false, true };
constexpr FeedbackDomains kBoth{ true, true };

std::string Field(const KeyValueTable& row, std::string_view column) {
    return row.at(std::string(column));
}

std::set<int64_t> Ids(const KeyValueTableArray& rows) {
    std::set<int64_t> ids;
    for (const KeyValueTable& row : rows) {
        ids.insert(std::stoll(Field(row, DbSchema::kListingReportsId)));
    }
    return ids;
}

// --- §1.5: what the database refuses ------------------------------------------

TEST(ListingReportsTest, InsertsAReportWithItsDefaults) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("InsertsAReportWithItsDefaults", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        ListingReports reports(databaseHelper);

        KeyValueTable values = ListingTest::MakeReport(
            DbSchema::kListingReportsKindClosed, kListingReportsVenueId, listings.venueId);
        values[std::string(DbSchema::kListingReportsEffectiveDateUs)] = "1790000000000000";
        const int64_t id = reports.Insert(transaction, values);
        EXPECT_GT(id, 0);

        KeyValueTable row = reports.GetById(transaction, id);
        ASSERT_FALSE(row.empty());
        EXPECT_EQ(Field(row, DbSchema::kListingReportsKind), "closed");
        EXPECT_EQ(Field(row, kListingReportsVenueId), StringFromInt(listings.venueId));
        EXPECT_EQ(Field(row, DbSchema::kListingReportsEffectiveDateUs), "1790000000000000");
        EXPECT_EQ(Field(row, DbSchema::kListingReportsStatus), "new");
        EXPECT_EQ(Field(row, DbSchema::kListingReportsSource), "site");
        EXPECT_EQ(Field(row, DbSchema::kListingReportsFromMember), "f");
        EXPECT_EQ(Field(row, DbSchema::kListingReportsFromOwner), "f");
        EXPECT_EQ(Field(row, DbSchema::kListingReportsVerifiedStamped), "f");
        EXPECT_EQ(Field(row, DbSchema::kListingReportsPersonId), "");
        EXPECT_EQ(Field(row, DbSchema::kListingReportsReviewedUs), "");
        EXPECT_TRUE(reports.GetById(transaction, id + 1000).empty());
    });
}

// Every kind but a tip names exactly one listing, of any of the seven types.
TEST(ListingReportsTest, EveryTargetTypeIsAccepted) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("EveryTargetTypeIsAccepted", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        ListingReports reports(databaseHelper);
        const std::pair<std::string_view, int64_t> targets[] = {
            { kListingReportsVenueId, listings.venueId },
            { kListingReportsOrganizationId, listings.organizationId },
            { kListingReportsPlaceId, listings.placeId },
            { kListingReportsServiceListingId, listings.serviceListingId },
            { kListingReportsGuidePageId, listings.guidePageId },
            { kListingReportsSeriesId, listings.seriesId },
            { kListingReportsEventId, listings.eventId },
        };
        for (const auto& [column, id] : targets) {
            EXPECT_GT(reports.Insert(transaction, ListingTest::MakeReport(
                DbSchema::kListingReportsKindOutOfDate, column, id)), 0) << column;
        }
        EXPECT_GT(reports.Insert(transaction, ListingTest::MakeReport(
            DbSchema::kListingReportsKindTip, "", 0)), 0);
    });
}

TEST(ListingReportsTest, UnknownKindIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("UnknownKindIsRefused", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        EXPECT_THROW(ListingReports(databaseHelper).Insert(transaction, ListingTest::MakeReport(
            "rumor", kListingReportsVenueId, listings.venueId)), std::exception);
    });
}

TEST(ListingReportsTest, UnknownSourceIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("UnknownSourceIsRefused", [&](Transaction& transaction) {
        KeyValueTable values = ListingTest::MakeReport(DbSchema::kListingReportsKindTip, "", 0);
        values[std::string(DbSchema::kListingReportsSource)] = "carrier-pigeon";
        EXPECT_THROW(ListingReports(testDb.GetDatabaseHelper()).Insert(transaction, values),
                     std::exception);
    });
}

TEST(ListingReportsTest, UnknownStatusIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("UnknownStatusIsRefused", [&](Transaction& transaction) {
        KeyValueTable values = ListingTest::MakeReport(DbSchema::kListingReportsKindTip, "", 0);
        values[std::string(DbSchema::kListingReportsStatus)] = "maybe";
        EXPECT_THROW(ListingReports(testDb.GetDatabaseHelper()).Insert(transaction, values),
                     std::exception);
    });
}

// ReportTargetMatchesKind: a tip names nothing we list...
TEST(ListingReportsTest, ATipWithATargetIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ATipWithATargetIsRefused", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        EXPECT_THROW(ListingReports(databaseHelper).Insert(transaction, ListingTest::MakeReport(
            DbSchema::kListingReportsKindTip, kListingReportsVenueId, listings.venueId)),
            std::exception);
    });
}

// ...and everything else names exactly one thing.
TEST(ListingReportsTest, AReportWithoutATargetIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AReportWithoutATargetIsRefused", [&](Transaction& transaction) {
        EXPECT_THROW(ListingReports(testDb.GetDatabaseHelper()).Insert(transaction,
            ListingTest::MakeReport(DbSchema::kListingReportsKindOutOfDate, "", 0)),
            std::exception);
    });
}

TEST(ListingReportsTest, AReportWithTwoTargetsIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AReportWithTwoTargetsIsRefused", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        KeyValueTable values = ListingTest::MakeReport(
            DbSchema::kListingReportsKindClosed, kListingReportsVenueId, listings.venueId);
        values[std::string(kListingReportsEventId)] = StringFromInt(listings.eventId);
        EXPECT_THROW(ListingReports(databaseHelper).Insert(transaction, values), std::exception);
    });
}

// "Since when?" belongs to a closure or a move.
TEST(ListingReportsTest, ADateOnTheWrongKindIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ADateOnTheWrongKindIsRefused", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        KeyValueTable values = ListingTest::MakeReport(
            DbSchema::kListingReportsKindNewInfo, kListingReportsVenueId, listings.venueId);
        values[std::string(DbSchema::kListingReportsEffectiveDateUs)] = "1790000000000000";
        EXPECT_THROW(ListingReports(databaseHelper).Insert(transaction, values), std::exception);
    });
}

TEST(ListingReportsTest, AMessageOverTheDatabaseLimitIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AMessageOverTheDatabaseLimitIsRefused", [&](Transaction& transaction) {
        KeyValueTable values = ListingTest::MakeReport(DbSchema::kListingReportsKindTip, "", 0);
        values[std::string(DbSchema::kListingReportsMessage)] =
            std::string(DbSchema::kListingReportsMessageMaxLength + 1, 'a');
        EXPECT_THROW(ListingReports(testDb.GetDatabaseHelper()).Insert(transaction, values),
                     std::exception);
    });
}

// Deleting a listing deletes what was said about it.
TEST(ListingReportsTest, DeletingAListingDeletesItsReports) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DeletingAListingDeletesItsReports", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        ListingReports reports(databaseHelper);
        const int64_t aboutVenue = reports.Insert(transaction, ListingTest::MakeReport(
            DbSchema::kListingReportsKindClosed, kListingReportsVenueId, listings.venueId));
        const int64_t aboutSeries = reports.Insert(transaction, ListingTest::MakeReport(
            DbSchema::kListingReportsKindOutOfDate, kListingReportsSeriesId, listings.seriesId));

        Venues(databaseHelper).DeleteVenue(transaction, listings.venueId);
        EXPECT_TRUE(reports.GetById(transaction, aboutVenue).empty());
        EXPECT_FALSE(reports.GetById(transaction, aboutSeries).empty());

        transaction.RunSqlStatement("DELETE FROM series WHERE id = $1",
                                    StringFromInt(listings.seriesId));
        EXPECT_TRUE(reports.GetById(transaction, aboutSeries).empty());
    });
}

// Deleting an account deletes what it sent; a signed-out report stays.
TEST(ListingReportsTest, DeletingAPersonDeletesTheirReports) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DeletingAPersonDeletesTheirReports", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t personId =
            ListingTest::AddPerson(transaction, databaseHelper, "reporter@example.com");
        ListingReports reports(databaseHelper);
        KeyValueTable values = ListingTest::MakeReport(
            DbSchema::kListingReportsKindClosed, kListingReportsVenueId, listings.venueId);
        values[std::string(DbSchema::kListingReportsPersonId)] = StringFromInt(personId);
        const int64_t theirs = reports.Insert(transaction, values);
        const int64_t anonymous = reports.Insert(transaction, ListingTest::MakeReport(
            DbSchema::kListingReportsKindClosed, kListingReportsVenueId, listings.venueId));

        People(databaseHelper).DeletePerson(transaction, personId);
        EXPECT_TRUE(reports.GetById(transaction, theirs).empty());
        EXPECT_FALSE(reports.GetById(transaction, anonymous).empty());
    });
}

// --- §2.1: the helper ---------------------------------------------------------

TEST(ListingReportsTest, ListForPersonIsNewestFirstAndOnlyTheirs) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ListForPersonIsNewestFirstAndOnlyTheirs", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t riley = ListingTest::AddPerson(transaction, databaseHelper, "riley@example.com");
        const int64_t sam = ListingTest::AddPerson(transaction, databaseHelper, "sam@example.com");
        ListingReports reports(databaseHelper);
        auto addFor = [&](int64_t personId, std::string_view createdUs) {
            KeyValueTable values = ListingTest::MakeReport(
                DbSchema::kListingReportsKindClosed, kListingReportsVenueId, listings.venueId);
            values[std::string(DbSchema::kListingReportsPersonId)] = StringFromInt(personId);
            values[std::string(DbSchema::kListingReportsCreatedUs)] = std::string(createdUs);
            return reports.Insert(transaction, values);
        };
        const int64_t older = addFor(riley, "1700000000000000");
        const int64_t newer = addFor(riley, "1700000100000000");
        addFor(sam, "1700000200000000");

        KeyValueTableArray rows = reports.ListForPerson(transaction, riley);
        ASSERT_EQ(rows.size(), 2u);
        EXPECT_EQ(Field(rows[0], DbSchema::kListingReportsId), StringFromInt(newer));
        EXPECT_EQ(Field(rows[1], DbSchema::kListingReportsId), StringFromInt(older));
    });
}

// Pin-down 10: an events curator never sees a guide report and a guide curator
// never sees an event report; both see venue reports and tips.
TEST(ListingReportsTest, TheQueueKeepsEachCuratorToTheirDomain) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheQueueKeepsEachCuratorToTheirDomain", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        ListingReports reports(databaseHelper);
        auto add = [&](std::string_view kind, std::string_view column, int64_t id) {
            return reports.Insert(transaction, ListingTest::MakeReport(kind, column, id));
        };
        const std::string_view outOfDate = DbSchema::kListingReportsKindOutOfDate;
        const int64_t event = add(outOfDate, kListingReportsEventId, listings.eventId);
        const int64_t series = add(outOfDate, kListingReportsSeriesId, listings.seriesId);
        const int64_t venue = add(outOfDate, kListingReportsVenueId, listings.venueId);
        const int64_t tip = add(DbSchema::kListingReportsKindTip, "", 0);
        const int64_t organization = add(outOfDate, kListingReportsOrganizationId, listings.organizationId);
        const int64_t place = add(outOfDate, kListingReportsPlaceId, listings.placeId);
        const int64_t service = add(outOfDate, kListingReportsServiceListingId, listings.serviceListingId);
        const int64_t page = add(outOfDate, kListingReportsGuidePageId, listings.guidePageId);

        EXPECT_EQ(Ids(reports.ListForQueue(transaction, "", kEventsOnly, false, 100, 0)),
                  (std::set<int64_t>{ event, series, venue, tip }));
        EXPECT_EQ(Ids(reports.ListForQueue(transaction, "", kGuideOnly, false, 100, 0)),
                  (std::set<int64_t>{ venue, tip, organization, place, service, page }));
        EXPECT_EQ(Ids(reports.ListForQueue(transaction, "", kBoth, false, 100, 0)),
                  (std::set<int64_t>{ event, series, venue, tip, organization, place, service, page }));
        EXPECT_TRUE(reports.ListForQueue(transaction, "", FeedbackDomains{}, false, 100, 0).empty());

        EXPECT_EQ(reports.CountNew(transaction, kEventsOnly), 4);
        EXPECT_EQ(reports.CountNew(transaction, kGuideOnly), 6);
        EXPECT_EQ(reports.CountNew(transaction, kBoth), 8);
    });
}

TEST(ListingReportsTest, TheQueueFiltersByStatusAndMembersAndPages) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheQueueFiltersByStatusAndMembersAndPages", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingReports reports(databaseHelper);
        auto addTip = [&](std::string_view createdUs, bool fromMember) {
            KeyValueTable values = ListingTest::MakeReport(DbSchema::kListingReportsKindTip, "", 0);
            values[std::string(DbSchema::kListingReportsCreatedUs)] = std::string(createdUs);
            values[std::string(DbSchema::kListingReportsFromMember)] = fromMember ? "true" : "false";
            return reports.Insert(transaction, values);
        };
        const int64_t first = addTip("1700000000000000", false);
        const int64_t second = addTip("1700000100000000", true);
        const int64_t third = addTip("1700000200000000", false);
        ASSERT_TRUE(reports.Decide(transaction, first, DbSchema::kListingReportsStatusDismissed,
                                   0, "spam", false));

        EXPECT_EQ(Ids(reports.ListForQueue(transaction, "new", kBoth, false, 100, 0)),
                  (std::set<int64_t>{ second, third }));
        EXPECT_EQ(Ids(reports.ListForQueue(transaction, "dismissed", kBoth, false, 100, 0)),
                  (std::set<int64_t>{ first }));
        EXPECT_EQ(Ids(reports.ListForQueue(transaction, "", kBoth, true, 100, 0)),
                  (std::set<int64_t>{ second }));

        // Newest first, a page at a time.
        KeyValueTableArray page = reports.ListForQueue(transaction, "", kBoth, false, 2, 0);
        ASSERT_EQ(page.size(), 2u);
        EXPECT_EQ(Field(page[0], DbSchema::kListingReportsId), StringFromInt(third));
        EXPECT_EQ(Field(page[1], DbSchema::kListingReportsId), StringFromInt(second));
        page = reports.ListForQueue(transaction, "", kBoth, false, 2, 2);
        ASSERT_EQ(page.size(), 1u);
        EXPECT_EQ(Field(page[0], DbSchema::kListingReportsId), StringFromInt(first));
    });
}

// The workers' emails: new items in the window, oldest first, never a photo
// removal, never a decided one.
TEST(ListingReportsTest, ListNewSinceIsTheWindowOldestFirstWithoutPhotoRemovals) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ListNewSinceIsTheWindow", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        ListingReports reports(databaseHelper);
        auto add = [&](std::string_view kind, std::string_view column, int64_t id,
                       std::string_view createdUs) {
            KeyValueTable values = ListingTest::MakeReport(kind, column, id);
            values[std::string(DbSchema::kListingReportsCreatedUs)] = std::string(createdUs);
            return reports.Insert(transaction, values);
        };
        add(DbSchema::kListingReportsKindTip, "", 0, "1000");  // at the stamp: told already
        const int64_t inWindowLater = add(DbSchema::kListingReportsKindClosed,
            kListingReportsEventId, listings.eventId, "3000");
        const int64_t inWindowEarlier = add(DbSchema::kListingReportsKindTip, "", 0, "2000");
        add(DbSchema::kListingReportsKindPhotoRemoval, kListingReportsEventId, listings.eventId, "2500");
        const int64_t decided = add(DbSchema::kListingReportsKindTip, "", 0, "2600");
        ASSERT_TRUE(reports.Decide(transaction, decided, DbSchema::kListingReportsStatusResolved,
                                   0, "added", false));
        add(DbSchema::kListingReportsKindTip, "", 0, "5000");  // after the window
        add(DbSchema::kListingReportsKindOutOfDate, kListingReportsPlaceId, listings.placeId, "2700");

        KeyValueTableArray rows = reports.ListNewSince(transaction, 1000, 4000, kEventsOnly);
        ASSERT_EQ(rows.size(), 2u);
        EXPECT_EQ(Field(rows[0], DbSchema::kListingReportsId), StringFromInt(inWindowEarlier));
        EXPECT_EQ(Field(rows[1], DbSchema::kListingReportsId), StringFromInt(inWindowLater));
    });
}

TEST(ListingReportsTest, OnlyTheSenderEditsTheirReportAndOnlyWhileNew) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OnlyTheSenderEditsTheirReport", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t riley = ListingTest::AddPerson(transaction, databaseHelper, "riley@example.com");
        const int64_t sam = ListingTest::AddPerson(transaction, databaseHelper, "sam@example.com");
        ListingReports reports(databaseHelper);
        KeyValueTable values = ListingTest::MakeReport(
            DbSchema::kListingReportsKindOutOfDate, kListingReportsVenueId, listings.venueId);
        values[std::string(DbSchema::kListingReportsPersonId)] = StringFromInt(riley);
        values[std::string(DbSchema::kListingReportsUpdatedUs)] = "0";
        const int64_t id = reports.Insert(transaction, values);

        ListingReportEdit edit;
        edit.kind = std::string(DbSchema::kListingReportsKindMoved);
        edit.message = "It moved to Pike Street.";
        edit.effectiveDateUs = 1790000000000000;
        edit.replyEmail = "riley@example.com";
        EXPECT_FALSE(reports.UpdateOwn(transaction, id, sam, edit));
        ASSERT_TRUE(reports.UpdateOwn(transaction, id, riley, edit));

        KeyValueTable row = reports.GetById(transaction, id);
        EXPECT_EQ(Field(row, DbSchema::kListingReportsKind), "moved");
        EXPECT_EQ(Field(row, DbSchema::kListingReportsMessage), "It moved to Pike Street.");
        EXPECT_EQ(Field(row, DbSchema::kListingReportsEffectiveDateUs), "1790000000000000");
        EXPECT_EQ(Field(row, DbSchema::kListingReportsReplyEmail), "riley@example.com");
        EXPECT_NE(Field(row, DbSchema::kListingReportsUpdatedUs), "0");

        // Clearing the date stores NULL.
        edit.kind = std::string(DbSchema::kListingReportsKindNewInfo);
        edit.effectiveDateUs.reset();
        ASSERT_TRUE(reports.UpdateOwn(transaction, id, riley, edit));
        EXPECT_EQ(Field(reports.GetById(transaction, id), DbSchema::kListingReportsEffectiveDateUs), "");

        ASSERT_TRUE(reports.Decide(transaction, id, DbSchema::kListingReportsStatusResolved,
                                   sam, "fixed", false));
        EXPECT_FALSE(reports.UpdateOwn(transaction, id, riley, edit));
    });
}

TEST(ListingReportsTest, OnlyTheSenderWithdrawsTheirReportAndOnlyWhileNew) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OnlyTheSenderWithdrawsTheirReport", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        const int64_t riley = ListingTest::AddPerson(transaction, databaseHelper, "riley@example.com");
        const int64_t sam = ListingTest::AddPerson(transaction, databaseHelper, "sam@example.com");
        ListingReports reports(databaseHelper);
        auto addTip = [&]() {
            KeyValueTable values = ListingTest::MakeReport(DbSchema::kListingReportsKindTip, "", 0);
            values[std::string(DbSchema::kListingReportsPersonId)] = StringFromInt(riley);
            return reports.Insert(transaction, values);
        };
        const int64_t open = addTip();
        const int64_t decided = addTip();
        ASSERT_TRUE(reports.Decide(transaction, decided, DbSchema::kListingReportsStatusDismissed,
                                   sam, "", false));

        EXPECT_FALSE(reports.DeleteOwn(transaction, open, sam));
        EXPECT_FALSE(reports.DeleteOwn(transaction, decided, riley));
        EXPECT_TRUE(reports.DeleteOwn(transaction, open, riley));
        EXPECT_TRUE(reports.GetById(transaction, open).empty());
        EXPECT_FALSE(reports.GetById(transaction, decided).empty());
    });
}

TEST(ListingReportsTest, DecideStampsTheReviewOnceOnly) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DecideStampsTheReviewOnceOnly", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, databaseHelper);
        const int64_t curator = ListingTest::AddPerson(transaction, databaseHelper, "cass@example.com");
        ListingReports reports(databaseHelper);
        const int64_t id = reports.Insert(transaction, ListingTest::MakeReport(
            DbSchema::kListingReportsKindClosed, kListingReportsVenueId, listings.venueId));
        const int64_t before = std::stoll(transaction.RunSqlStatementReturningOneValue("SELECT now_us()"));

        ASSERT_TRUE(reports.Decide(transaction, id, DbSchema::kListingReportsStatusResolved,
                                   curator, "Confirmed with the owner.", true));
        KeyValueTable row = reports.GetById(transaction, id);
        EXPECT_EQ(Field(row, DbSchema::kListingReportsStatus), "resolved");
        EXPECT_EQ(Field(row, DbSchema::kListingReportsReviewedByPersonId), StringFromInt(curator));
        EXPECT_GE(std::stoll(Field(row, DbSchema::kListingReportsReviewedUs)), before);
        EXPECT_EQ(Field(row, DbSchema::kListingReportsReviewNotes), "Confirmed with the owner.");
        EXPECT_EQ(Field(row, DbSchema::kListingReportsVerifiedStamped), "t");

        EXPECT_FALSE(reports.Decide(transaction, id, DbSchema::kListingReportsStatusDismissed,
                                    curator, "again", false));
        EXPECT_EQ(Field(reports.GetById(transaction, id), DbSchema::kListingReportsStatus), "resolved");
    });
}

// Pin-down 13: decided items older than the cutoff go; new ones stay whatever
// their age.
TEST(ListingReportsTest, DeleteDecidedBeforeKeepsNewReports) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DeleteDecidedBeforeKeepsNewReports", [&](Transaction& transaction) {
        DatabaseHelper databaseHelper = testDb.GetDatabaseHelper();
        ListingReports reports(databaseHelper);
        auto addTip = [&]() {
            return reports.Insert(transaction,
                ListingTest::MakeReport(DbSchema::kListingReportsKindTip, "", 0));
        };
        const int64_t oldResolved = addTip();
        const int64_t oldDismissed = addTip();
        const int64_t recentResolved = addTip();
        const int64_t stillNew = addTip();
        ASSERT_TRUE(reports.Decide(transaction, oldResolved, "resolved", 0, "", false));
        ASSERT_TRUE(reports.Decide(transaction, oldDismissed, "dismissed", 0, "", false));
        ASSERT_TRUE(reports.Decide(transaction, recentResolved, "resolved", 0, "", false));
        transaction.RunSqlStatement(
            "UPDATE listing_reports SET reviewed_us = 1000 WHERE id IN ($1, $2)",
            StringFromInt(oldResolved), StringFromInt(oldDismissed));
        transaction.RunSqlStatement(
            "UPDATE listing_reports SET created_us = 1000 WHERE id = $1", StringFromInt(stillNew));

        EXPECT_EQ(reports.DeleteDecidedBefore(transaction, 2000), 2);
        EXPECT_TRUE(reports.GetById(transaction, oldResolved).empty());
        EXPECT_TRUE(reports.GetById(transaction, oldDismissed).empty());
        EXPECT_FALSE(reports.GetById(transaction, recentResolved).empty());
        EXPECT_FALSE(reports.GetById(transaction, stillNew).empty());
    });
}

}  // namespace
}  // namespace TableHelpers
