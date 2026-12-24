#include "business_logic/events/submission_helper.h"

#include <functional>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "business_logic/auth/person.h"
#include "business_logic/images/image_helper.h"
#include "business_logic/person_merge/person_merge_helper.h"
#include "business_logic/person_merge/person_merge_rules.h"
#include "db_schema/admin_alerts.h"
#include "db_schema/categories.h"
#include "db_schema/event_submissions.h"
#include "db_schema/events.h"
#include "db_schema/people.h"
#include "db_schema/scene_tags.h"
#include "business_logic/events/adult_event_settings.h"
#include "db_schema/series.h"
#include "db_schema/venue_profiles.h"
#include "sql_util/table_helpers/venue_profiles.h"
#include "db_schema/venues.h"
#include "sql_util/table_helpers/admin_alerts.h"
#include "sql_util/table_helpers/photo_test_support.h"
#include "test/src/util/database_test_helper.h"
#include "util/mail/mail_helper_test_util.h"
#include "util/secrets/secret_keys.h"
#include "util/types.h"

// EV3 §3.1 — SubmissionHelper: the submit door, "My submissions", withdrawal,
// and the curator's side of a submitted date.
namespace Events {
namespace {

constexpr int64_t kCuratorId = 77;  // reviewer ids aren't FKs (EV1 OQ8 (e))
constexpr int64_t kUsPerHour = 3'600LL * 1'000'000LL;
constexpr int64_t kUsPerWeek = 7 * kUsPerDay;

// Two venues and a small vocabulary, built at the top of each test (no
// fixtures). `retired` is a disabled category.
struct World {
    int64_t venueOne = 0;
    int64_t venueTwo = 0;
};

World MakeWorld(Transaction& transaction, DatabaseHelper databaseHelper) {
    World world;
    TableHelpers::Venues venues(databaseHelper);
    world.venueOne = venues.AddVenue(transaction, { { std::string(DbSchema::kVenuesName), "Venue One" } });
    world.venueTwo = venues.AddVenue(transaction, { { std::string(DbSchema::kVenuesName), "Venue Two" } });

    TableHelpers::Categories categories(databaseHelper);
    int64_t sortOrder = 10;
    for (std::string_view slug : { "dance", "music", "food", "art", "retired" }) {
        categories.AddCategory(transaction, {
            { std::string(DbSchema::kCategoriesSlug), std::string(slug) },
            { std::string(DbSchema::kCategoriesDisplayName), std::string(slug) },
            { std::string(DbSchema::kCategoriesSortOrder), StringFromInt(sortOrder += 10) },
            { std::string(DbSchema::kCategoriesEnabled), slug == "retired" ? "false" : "true" },
        });
    }
    TableHelpers::SceneTags sceneTags(databaseHelper);
    for (std::string_view slug : { "all-ages", "sober", "outdoors", "late-night" }) {
        sceneTags.AddSceneTag(transaction, {
            { std::string(DbSchema::kSceneTagsSlug), std::string(slug) },
            { std::string(DbSchema::kSceneTagsDisplayName), std::string(slug) },
            { std::string(DbSchema::kSceneTagsSortOrder), StringFromInt(sortOrder += 10) },
        });
    }
    return world;
}

int64_t NowUs(Transaction& transaction) {
    return std::stoll(transaction.RunSqlStatementReturningOneValue("SELECT now_us()"));
}

int64_t AddVerifiedPerson(Transaction& transaction, DatabaseHelper databaseHelper,
                          std::string_view email) {
    Auth::PersonHelper(databaseHelper).CreateFullyValidatedUser(
        transaction, { std::string(email), "Sam", "Sample" }, "Password123!");
    return std::stoll(TableHelpers::People(databaseHelper)
                          .LookupPersonByEmail(transaction, email)
                          .at(std::string(DbSchema::kPeopleId)));
}

// `dateCount` weekly dates, the first two days out.
SubmissionRequest MakeRequest(int64_t nowUs, size_t dateCount = 1) {
    SubmissionRequest request;
    request.title = "Sample Dance Night";
    request.agreed = true;
    for (size_t index = 0; index < dateCount; ++index) {
        request.dates.push_back({ nowUs + 2 * kUsPerDay + static_cast<int64_t>(index) * kUsPerWeek,
                                  std::nullopt });
    }
    return request;
}

std::string Column(const KeyValueTable& row, std::string_view column) {
    auto it = row.find(std::string(column));
    return it == row.end() ? std::string() : it->second;
}

KeyValueTable EventRow(Transaction& transaction, DatabaseHelper databaseHelper, int64_t eventId) {
    return TableHelpers::Events(databaseHelper).GetEvent(transaction, eventId);
}

KeyValueTable SubmissionRow(Transaction& transaction, DatabaseHelper databaseHelper, int64_t id) {
    return TableHelpers::EventSubmissions(databaseHelper).GetSubmission(transaction, id);
}

int64_t AddApprovedEvent(Transaction& transaction, DatabaseHelper databaseHelper,
                         std::string_view title, int64_t startsAtUs,
                         std::optional<int64_t> venueId,
                         std::string_view status = DbSchema::kEventsStatusApproved) {
    KeyValueTable values = {
        { std::string(DbSchema::kEventsTitle), std::string(title) },
        { std::string(DbSchema::kEventsStartsAtUs), StringFromInt(startsAtUs) },
        { std::string(DbSchema::kEventsStatus), std::string(status) },
    };
    if (venueId) values[std::string(DbSchema::kEventsVenueId)] = StringFromInt(*venueId);
    return TableHelpers::Events(databaseHelper).AddEvent(transaction, values);
}

class FailingMailHelper : public ::Mail::MailHelper {
public:
    void SendMail(const ::Mail::MailMessage&) override {
        throw std::runtime_error("smtp unavailable");
    }
};

// --- FindDuplicateHints (no database) ---

TEST(SubmissionHelperTest, NormalizeTitleKeepsOnlyLettersAndDigits) {
    EXPECT_EQ(NormalizeTitleForMatching("Drag-Brunch! 2026"), "dragbrunch2026");
    EXPECT_EQ(NormalizeTitleForMatching("drag brunch 2026"), "dragbrunch2026");
    EXPECT_EQ(NormalizeTitleForMatching("Sam's  Party"), "samsparty");
    // Other scripts' bytes are kept as they are.
    EXPECT_EQ(NormalizeTitleForMatching("Caf\xC3\xA9 Night"), "caf\xC3\xA9night");
    EXPECT_EQ(NormalizeTitleForMatching("!!! ---"), "");
}

TEST(SubmissionHelperTest, DuplicateHintsByVenueOrTitleInsideThreeHours) {
    const int64_t startsAtUs = 1'000'000'000'000LL;
    std::vector<DuplicateCandidate> candidates = {
        { 1, "Something Else", startsAtUs + 3 * kUsPerHour, 5 },          // venue, at the edge
        { 2, "SAMPLE dance-night", startsAtUs - 2 * kUsPerHour, std::nullopt },  // title
        { 3, "Something Else", startsAtUs + 3 * kUsPerHour + 1, 5 },      // just outside
        { 4, "Sample Dance Night", startsAtUs + 4 * kUsPerHour, 5 },      // a 4-hour gap
        { 5, "Something Else", startsAtUs, 6 },                           // other venue and title
    };
    std::vector<DuplicateCandidate> matches =
        FindDuplicateHints("Sample Dance Night", startsAtUs, 5, candidates);
    ASSERT_EQ(matches.size(), 2u);
    EXPECT_EQ(matches[0].eventId, 1);
    EXPECT_EQ(matches[1].eventId, 2);

    // No venue on the new date: only the title can match.
    matches = FindDuplicateHints("Sample Dance Night", startsAtUs, std::nullopt, candidates);
    ASSERT_EQ(matches.size(), 1u);
    EXPECT_EQ(matches[0].eventId, 2);
}

TEST(SubmissionHelperTest, ATitleOfOnlyPunctuationMatchesNothing) {
    std::vector<DuplicateCandidate> candidates = { { 1, "???", 1000, std::nullopt } };
    EXPECT_TRUE(FindDuplicateHints("!!!", 1000, std::nullopt, candidates).empty());
}

// --- Submit ---

TEST(SubmissionHelperTest, SubmitWritesPendingSubmittedDates) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SubmitWritesPendingSubmittedDates", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");

        SubmissionRequest request = MakeRequest(NowUs(transaction), 3);
        request.title = "  Sample Dance Night  ";
        request.dates[1].endsAtUs = request.dates[1].startsAtUs + 3 * kUsPerHour;
        request.venueId = world.venueOne;
        request.description = "Bring water.";
        request.url = "https://example.org/sample";
        request.costText = "$5 at the door";
        request.locationText = "Upstairs";
        request.categorySlugs = { "dance", "music" };
        request.sceneTagSlugs = { "sober" };
        request.regularThing = true;
        request.relationship = std::string(DbSchema::kEventSubmissionsRelationshipOrganizer);
        request.submitterNote = "Second Saturdays.";

        SubmitResult result = SubmissionHelper(db).Submit(transaction, *secrets, request, personId);
        ASSERT_TRUE(result.ok) << result.errorCode;
        ASSERT_GT(result.submissionId, 0);
        ASSERT_EQ(result.eventIds.size(), 3u);
        EXPECT_TRUE(result.ignoredCategorySlugs.empty());

        KeyValueTable submission = SubmissionRow(transaction, db, result.submissionId);
        EXPECT_EQ(Column(submission, DbSchema::kEventSubmissionsSubmittedByPersonId), StringFromInt(personId));
        EXPECT_EQ(Column(submission, DbSchema::kEventSubmissionsRelationship), "organizer");
        EXPECT_EQ(Column(submission, DbSchema::kEventSubmissionsRegularThing), "t");
        EXPECT_EQ(Column(submission, DbSchema::kEventSubmissionsSubmitterNote), "Second Saturdays.");

        for (size_t index = 0; index < 3; ++index) {
            KeyValueTable event = EventRow(transaction, db, result.eventIds[index]);
            EXPECT_EQ(Column(event, DbSchema::kEventsTitle), "Sample Dance Night");
            EXPECT_EQ(Column(event, DbSchema::kEventsStartsAtUs), StringFromInt(request.dates[index].startsAtUs));
            EXPECT_EQ(Column(event, DbSchema::kEventsOrigin), DbSchema::kEventsOriginUserSubmitted);
            EXPECT_EQ(Column(event, DbSchema::kEventsStatus), DbSchema::kEventsStatusPending);
            EXPECT_EQ(Column(event, DbSchema::kEventsCreatedByPersonId), StringFromInt(personId));
            EXPECT_EQ(Column(event, DbSchema::kEventsSubmissionId), StringFromInt(result.submissionId));
            EXPECT_TRUE(Column(event, DbSchema::kEventsSourceId).empty());
            EXPECT_TRUE(Column(event, DbSchema::kEventsExternalKey).empty());
            EXPECT_EQ(Column(event, DbSchema::kEventsVenueId), StringFromInt(world.venueOne));
            EXPECT_EQ(Column(event, DbSchema::kEventsUrl), "https://example.org/sample");
            EXPECT_EQ(Column(event, DbSchema::kEventsCostText), "$5 at the door");
            EXPECT_EQ(Column(event, DbSchema::kEventsLocationText), "Upstairs");
            EXPECT_EQ(Column(event, DbSchema::kEventsDescription), "Bring water.");
            EXPECT_EQ(TableHelpers::EventCategoryAssignments(db).GetForEvent(transaction, result.eventIds[index]).size(), 2u);
            EXPECT_EQ(TableHelpers::EventSceneTagAssignments(db).GetForEvent(transaction, result.eventIds[index]).size(), 1u);
        }
        EXPECT_EQ(Column(EventRow(transaction, db, result.eventIds[1]), DbSchema::kEventsEndsAtUs),
                  StringFromInt(*request.dates[1].endsAtUs));
        EXPECT_TRUE(Column(EventRow(transaction, db, result.eventIds[0]), DbSchema::kEventsEndsAtUs).empty());
    });
}

// Each check, with the field (and date) it belongs to. None of them writes.
TEST(SubmissionHelperTest, EveryValidationCode) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("EveryValidationCode", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        const int64_t nowUs = NowUs(transaction);

        struct Case {
            std::string_view name;
            std::function<void(SubmissionRequest&)> change;
            std::string_view errorCode;
            std::string_view field;
            int64_t dateIndex = -1;
        };
        const std::vector<Case> cases = {
            { "not agreed", [](SubmissionRequest& r) { r.agreed = false; },
              kSubmissionErrorNotAgreed, "agreed" },
            { "title too short", [](SubmissionRequest& r) { r.title = "ab"; },
              kSubmissionErrorTitleLength, "title" },
            { "title only spaces", [](SubmissionRequest& r) { r.title = "  a   "; },
              kSubmissionErrorTitleLength, "title" },
            { "title too long", [](SubmissionRequest& r) { r.title = std::string(121, 'a'); },
              kSubmissionErrorTitleLength, "title" },
            { "no dates", [](SubmissionRequest& r) { r.dates.clear(); },
              kSubmissionErrorNoDates, "dates" },
            { "too soon", [&](SubmissionRequest& r) {
                  r.dates.push_back({ nowUs + 30 * 60'000'000LL, std::nullopt }); },
              kSubmissionErrorStartTooSoon, "dates", 1 },
            { "too far", [&](SubmissionRequest& r) { r.dates[0].startsAtUs = nowUs + 366 * kUsPerDay; },
              kSubmissionErrorStartTooFar, "dates", 0 },
            { "end at start", [](SubmissionRequest& r) { r.dates[0].endsAtUs = r.dates[0].startsAtUs; },
              kEventErrorEndBeforeStart, "dates", 0 },
            { "over four days", [](SubmissionRequest& r) {
                  r.dates[0].endsAtUs = r.dates[0].startsAtUs + 4 * kUsPerDay + 1; },
              kSubmissionErrorTooLong, "dates", 0 },
            { "same date twice", [](SubmissionRequest& r) { r.dates.push_back(r.dates[0]); },
              kSubmissionErrorDuplicateDate, "dates", 1 },
            { "unknown venue", [](SubmissionRequest& r) { r.venueId = 999999; },
              kEventErrorVenueNotFound, "venue_id" },
            { "venue zero", [](SubmissionRequest& r) { r.venueId = 0; },
              kEventErrorVenueNotFound, "venue_id" },
            { "long place", [](SubmissionRequest& r) { r.locationText = std::string(301, 'a'); },
              kSubmissionErrorFieldTooLong, "location_text" },
            { "long description", [](SubmissionRequest& r) { r.description = std::string(4001, 'a'); },
              kSubmissionErrorFieldTooLong, "description" },
            { "long cost", [](SubmissionRequest& r) { r.costText = std::string(101, 'a'); },
              kSubmissionErrorFieldTooLong, "cost_text" },
            { "long link", [](SubmissionRequest& r) { r.url = "https://example.org/" + std::string(481, 'a'); },
              kSubmissionErrorFieldTooLong, "url" },
            { "long note", [](SubmissionRequest& r) { r.submitterNote = std::string(1001, 'a'); },
              kSubmissionErrorFieldTooLong, "submitter_note" },
            { "ftp link", [](SubmissionRequest& r) { r.url = "ftp://example.org"; },
              kSubmissionErrorBadUrl, "url" },
            { "bare link", [](SubmissionRequest& r) { r.url = "example.org"; },
              kSubmissionErrorBadUrl, "url" },
            { "scheme only", [](SubmissionRequest& r) { r.url = "https://"; },
              kSubmissionErrorBadUrl, "url" },
            { "spaced link", [](SubmissionRequest& r) { r.url = "https://example.org/a b"; },
              kSubmissionErrorBadUrl, "url" },
            { "bad relationship", [](SubmissionRequest& r) { r.relationship = "fan"; },
              kSubmissionErrorBadRelationship, "relationship" },
            { "four categories", [](SubmissionRequest& r) {
                  r.categorySlugs = { "dance", "music", "food", "art" }; },
              kSubmissionErrorTooManyTags, "category_slugs" },
            { "four scenes", [](SubmissionRequest& r) {
                  r.sceneTagSlugs = { "all-ages", "sober", "outdoors", "late-night" }; },
              kSubmissionErrorTooManyTags, "scene_tag_slugs" },
        };

        SubmissionHelper helper(db);
        for (const Case& testCase : cases) {
            SubmissionRequest request = MakeRequest(nowUs);
            testCase.change(request);
            SubmitResult result = helper.Submit(transaction, *secrets, request, personId);
            EXPECT_FALSE(result.ok) << testCase.name;
            EXPECT_EQ(result.errorCode, testCase.errorCode) << testCase.name;
            EXPECT_EQ(result.errorField, testCase.field) << testCase.name;
            EXPECT_EQ(result.errorDateIndex, testCase.dateIndex) << testCase.name;
            EXPECT_FALSE(result.errorMessage.empty()) << testCase.name;
        }
        EXPECT_EQ(TableHelpers::EventSubmissions(db).CountSubmissionsSince(transaction, personId, 0), 0);
    });
}

// The edges of each range are allowed, and lengths count characters, not bytes.
TEST(SubmissionHelperTest, TheEdgesOfTheRangesAreAllowed) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheEdgesOfTheRangesAreAllowed", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        const int64_t nowUs = NowUs(transaction);

        SubmissionRequest request = MakeRequest(nowUs);
        // 120 two-byte characters: 240 bytes, but 120 characters.
        std::string title;
        for (int i = 0; i < 120; ++i) title += "\xC3\xA9";
        request.title = title;
        request.dates[0].startsAtUs = nowUs + 2 * kUsPerHour;
        request.dates[0].endsAtUs = request.dates[0].startsAtUs + 4 * kUsPerDay;
        request.dates.push_back({ nowUs + 364 * kUsPerDay, std::nullopt });
        request.url = "http://example.org/" + std::string(481, 'a');  // 500
        request.locationText = std::string(300, 'a');
        request.costText = std::string(100, 'a');
        request.description = std::string(4000, 'a');
        request.submitterNote = std::string(1000, 'a');
        request.categorySlugs = { "dance", "music", "food" };
        request.sceneTagSlugs = { "all-ages", "sober", "outdoors" };
        SubmitResult result = SubmissionHelper(db).Submit(transaction, *secrets, request, personId);
        EXPECT_TRUE(result.ok) << result.errorCode << " " << result.errorField;

        SubmissionRequest shortest = MakeRequest(nowUs);
        shortest.title = "abc";
        shortest.dates[0].startsAtUs += kUsPerHour;  // not the same start as above
        EXPECT_TRUE(SubmissionHelper(db).Submit(transaction, *secrets, shortest, personId).ok);
    });
}

// Twelve dates fit (with the pending limit raised to hold them); a thirteenth doesn't.
TEST(SubmissionHelperTest, TheThirteenthDateIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheThirteenthDateIsRefused", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        SubmissionSettingsUpdate update;
        update.maxPendingDates = 30;
        ASSERT_TRUE(SaveSubmissionSettings(*secrets, transaction, update).ok);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        const int64_t nowUs = NowUs(transaction);
        SubmissionHelper helper(db);

        SubmitResult thirteen = helper.Submit(transaction, *secrets, MakeRequest(nowUs, 13), personId);
        EXPECT_EQ(thirteen.errorCode, kSubmissionErrorTooManyDates);
        EXPECT_EQ(thirteen.errorField, "dates");

        SubmitResult twelve = helper.Submit(transaction, *secrets, MakeRequest(nowUs, 12), personId);
        ASSERT_TRUE(twelve.ok) << twelve.errorCode;
        EXPECT_EQ(twelve.eventIds.size(), 12u);
    });
}

TEST(SubmissionHelperTest, AnUnverifiedAccountIsRefused) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AnUnverifiedAccountIsRefused", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t unverified = TableHelpers::People(db).AddPerson(
            transaction, "unverified@example.com", "Sam", "Sample", "not-a-real-hash");
        SubmissionHelper helper(db);

        SubmitResult result = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction)), unverified);
        EXPECT_FALSE(result.ok);
        EXPECT_EQ(result.errorCode, kSubmissionErrorEmailNotVerified);
        // No such person at all reads the same way.
        EXPECT_EQ(helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction)), 999999).errorCode,
                  kSubmissionErrorEmailNotVerified);
        EXPECT_EQ(TableHelpers::EventSubmissions(db).CountSubmissionsSince(transaction, unverified, 0), 0);
    });
}

// A bot fills in the hidden field: it hears success, and nothing is written.
TEST(SubmissionHelperTest, TheHoneypotWritesNothing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheHoneypotWritesNothing", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionRequest request = MakeRequest(NowUs(transaction), 2);
        request.website = "https://example.org";
        // Even an otherwise-bad form gets the quiet answer.
        request.title = "x";

        SubmissionHelper helper(db);
        SubmitResult result = helper.Submit(transaction, *secrets, request, personId);
        EXPECT_TRUE(result.ok);
        EXPECT_EQ(result.submissionId, 0);
        EXPECT_TRUE(result.eventIds.empty());
        EXPECT_EQ(TableHelpers::EventSubmissions(db).CountSubmissionsSince(transaction, personId, 0), 0);
        EXPECT_TRUE(helper.GetMySubmissions(transaction, *secrets, personId).empty());
    });
}

TEST(SubmissionHelperTest, UnknownAndDisabledSlugsAreDroppedAndReported) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("UnknownAndDisabledSlugsAreDroppedAndReported", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionRequest request = MakeRequest(NowUs(transaction));
        // Four slugs, but only two resolve (one of them given twice).
        request.categorySlugs = { "dance", "nope", "retired", "dance", "music" };
        request.sceneTagSlugs = { "gone" };

        SubmitResult result = SubmissionHelper(db).Submit(transaction, *secrets, request, personId);
        ASSERT_TRUE(result.ok) << result.errorCode;
        EXPECT_EQ(result.ignoredCategorySlugs, (std::vector<std::string>{ "nope", "retired" }));
        EXPECT_EQ(result.ignoredSceneTagSlugs, (std::vector<std::string>{ "gone" }));
        EXPECT_EQ(TableHelpers::EventCategoryAssignments(db).GetForEvent(transaction, result.eventIds[0]).size(), 2u);
        EXPECT_TRUE(TableHelpers::EventSceneTagAssignments(db).GetForEvent(transaction, result.eventIds[0]).empty());
    });
}

// --- Rate limits ---

// The default of 10 waiting dates: reaching it is fine, passing it isn't.
TEST(SubmissionHelperTest, ThePendingDateLimitAtTheDefault) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ThePendingDateLimitAtTheDefault", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        const int64_t nowUs = NowUs(transaction);
        SubmissionHelper helper(db);

        auto submit = [&](size_t dates, int64_t offsetUs) {
            SubmissionRequest request = MakeRequest(nowUs, dates);
            for (SubmissionDate& date : request.dates) date.startsAtUs += offsetUs;
            return helper.Submit(transaction, *secrets, request, personId);
        };
        ASSERT_TRUE(submit(4, 0).ok);
        ASSERT_TRUE(submit(4, kUsPerHour).ok);
        ASSERT_TRUE(submit(2, 2 * kUsPerHour).ok);  // exactly 10

        SubmitResult over = submit(1, 3 * kUsPerHour);
        EXPECT_FALSE(over.ok);
        EXPECT_EQ(over.errorCode, kSubmissionErrorRateLimited);
        EXPECT_EQ(over.errorField, kSubmissionLimitMaxPendingDates);
        EXPECT_EQ(over.errorMessage,
                  "You can have up to 10 dates waiting for review at a time. You have 10 waiting, "
                  "and this would add 1. We'll get to them soon.");

        // Another person's limit is their own.
        int64_t otherId = AddVerifiedPerson(transaction, db, "other@example.com");
        EXPECT_TRUE(helper.Submit(transaction, *secrets, MakeRequest(nowUs), otherId).ok);
    });
}

// The default of 5 submissions in 24 hours.
TEST(SubmissionHelperTest, TheDailyLimitAtTheDefault) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheDailyLimitAtTheDefault", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        const int64_t nowUs = NowUs(transaction);
        SubmissionHelper helper(db);

        for (int64_t index = 0; index < 5; ++index) {
            SubmissionRequest request = MakeRequest(nowUs);
            request.dates[0].startsAtUs += index * kUsPerHour;
            ASSERT_TRUE(helper.Submit(transaction, *secrets, request, personId).ok) << index;
        }
        SubmitResult over = helper.Submit(transaction, *secrets, MakeRequest(nowUs + kUsPerDay), personId);
        EXPECT_EQ(over.errorCode, kSubmissionErrorRateLimited);
        EXPECT_EQ(over.errorField, kSubmissionLimitMaxSubmissionsPerDay);
        EXPECT_EQ(over.errorMessage, "You can send up to 5 submissions in 24 hours. Please try again later.");
    });
}

// A lowered setting applies to the very next submission, and a decided date
// frees its place.
TEST(SubmissionHelperTest, LoweredLimitsApplyToTheNextSubmission) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("LoweredLimitsApplyToTheNextSubmission", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        const int64_t nowUs = NowUs(transaction);
        SubmissionHelper helper(db);

        SubmitResult first = helper.Submit(transaction, *secrets, MakeRequest(nowUs, 2), personId);
        ASSERT_TRUE(first.ok);
        SubmissionSettingsUpdate update;
        update.maxPendingDates = 2;
        ASSERT_TRUE(SaveSubmissionSettings(*secrets, transaction, update).ok);

        SubmissionRequest next = MakeRequest(nowUs + kUsPerHour);
        SubmitResult refused = helper.Submit(transaction, *secrets, next, personId);
        EXPECT_EQ(refused.errorCode, kSubmissionErrorRateLimited);
        EXPECT_EQ(refused.errorMessage,
                  "You can have up to 2 dates waiting for review at a time. You have 2 waiting, "
                  "and this would add 1. We'll get to them soon.");

        // A curator decides one: there's room again.
        ASSERT_TRUE(helper.ReviewDate(transaction, first.eventIds[0], ReviewAction::Approve,
                                      kCuratorId, "", {}).review.ok);
        EXPECT_TRUE(helper.Submit(transaction, *secrets, next, personId).ok);

        update = {};
        update.maxSubmissionsPerDay = 2;
        ASSERT_TRUE(SaveSubmissionSettings(*secrets, transaction, update).ok);
        SubmitResult daily = helper.Submit(transaction, *secrets, MakeRequest(nowUs + 2 * kUsPerHour), personId);
        EXPECT_EQ(daily.errorField, kSubmissionLimitMaxSubmissionsPerDay);
        EXPECT_EQ(daily.errorMessage, "You can send up to 2 submissions in 24 hours. Please try again later.");
    });
}

// --- The pause switch ---

// While paused, even a good form is refused and nothing is written; the
// person's own submissions and withdrawing stay available. Resuming lets the
// same form through.
TEST(SubmissionHelperTest, APausedSubmitWritesNothing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("APausedSubmitWritesNothing", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        const int64_t nowUs = NowUs(transaction);
        SubmissionHelper helper(db);
        SubmitResult before = helper.Submit(transaction, *secrets, MakeRequest(nowUs), personId);
        ASSERT_TRUE(before.ok);

        SubmissionSettingsUpdate pause;
        pause.submissionsPaused = true;
        ASSERT_TRUE(SaveSubmissionSettings(*secrets, transaction, pause).ok);
        SubmissionRequest next = MakeRequest(nowUs + kUsPerHour, 2);
        SubmitResult paused = helper.Submit(transaction, *secrets, next, personId);
        EXPECT_FALSE(paused.ok);
        EXPECT_EQ(paused.errorCode, kSubmissionErrorPaused);
        EXPECT_TRUE(paused.errorField.empty());
        EXPECT_EQ(paused.errorMessage,
                  "We're not taking event submissions right now. Please check back soon.");
        EXPECT_TRUE(paused.eventIds.empty());
        EXPECT_EQ(TableHelpers::EventSubmissions(db).CountSubmissionsSince(transaction, personId, 0), 1);
        // The switch is checked before the form, so a bad form hears "paused" too.
        SubmissionRequest bad = next;
        bad.title = "x";
        EXPECT_EQ(helper.Submit(transaction, *secrets, bad, personId).errorCode, kSubmissionErrorPaused);

        EXPECT_EQ(helper.GetMySubmissions(transaction, *secrets, personId).size(), 1u);
        EXPECT_TRUE(helper.Withdraw(transaction, before.submissionId, personId).ok);

        pause.submissionsPaused = false;
        ASSERT_TRUE(SaveSubmissionSettings(*secrets, transaction, pause).ok);
        SubmitResult resumed = helper.Submit(transaction, *secrets, next, personId);
        ASSERT_TRUE(resumed.ok) << resumed.errorCode;
        EXPECT_EQ(resumed.eventIds.size(), 2u);
    });
}

// --- Duplicate hints, against the table ---

TEST(SubmissionHelperTest, PossibleDuplicatesAreApprovedEventsNearby) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("PossibleDuplicatesAreApprovedEventsNearby", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionRequest request = MakeRequest(NowUs(transaction), 2);
        request.venueId = world.venueOne;
        const int64_t startsAtUs = request.dates[0].startsAtUs;

        int64_t byVenue = AddApprovedEvent(transaction, db, "Something Else", startsAtUs + kUsPerHour, world.venueOne);
        int64_t byTitle = AddApprovedEvent(transaction, db, "SAMPLE dance-night", startsAtUs - 2 * kUsPerHour, world.venueTwo);
        // Not hinted: waiting for review (not the submitter's to see), and four hours off.
        AddApprovedEvent(transaction, db, "Sample Dance Night", startsAtUs, world.venueOne,
                         DbSchema::kEventsStatusPending);
        AddApprovedEvent(transaction, db, "Sample Dance Night", startsAtUs + 4 * kUsPerHour, world.venueOne);

        SubmitResult result = SubmissionHelper(db).Submit(transaction, *secrets, request, personId);
        ASSERT_TRUE(result.ok) << result.errorCode;
        ASSERT_EQ(result.possibleDuplicates.size(), 2u);
        std::set<int64_t> hinted;
        for (const DuplicateHint& hint : result.possibleDuplicates) {
            EXPECT_EQ(hint.dateIndex, 0u);
            hinted.insert(hint.eventId);
        }
        EXPECT_EQ(hinted, (std::set<int64_t>{ byVenue, byTitle }));
        // A hint never blocks: both dates were written.
        EXPECT_EQ(result.eventIds.size(), 2u);
    });
}

// --- My submissions and withdrawal ---

TEST(SubmissionHelperTest, MySubmissionsAreNewestFirstWithEachDatesState) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("MySubmissionsAreNewestFirstWithEachDatesState", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        int64_t otherId = AddVerifiedPerson(transaction, db, "other@example.com");
        const int64_t nowUs = NowUs(transaction);
        SubmissionHelper helper(db);

        SubmissionRequest olderRequest = MakeRequest(nowUs, 3);
        olderRequest.submitterNote = "Note for the curators";
        SubmitResult older = helper.Submit(transaction, *secrets, olderRequest, personId);
        SubmitResult newer = helper.Submit(transaction, *secrets, MakeRequest(nowUs + kUsPerHour), personId);
        helper.Submit(transaction, *secrets, MakeRequest(nowUs + 2 * kUsPerHour), otherId);
        ASSERT_TRUE(older.ok && newer.ok);

        ASSERT_TRUE(helper.ReviewDate(transaction, older.eventIds[0], ReviewAction::Approve,
                                      kCuratorId, "looks right", {}).review.ok);
        SubmissionDecision decision{ std::string(DbSchema::kEventSubmissionsRejectReasonPast),
                                     std::string("That one's already happened.") };
        ASSERT_TRUE(helper.ReviewDate(transaction, older.eventIds[1], ReviewAction::Reject,
                                      kCuratorId, "curator-only note", decision).review.ok);
        ASSERT_TRUE(helper.Withdraw(transaction, newer.submissionId, personId).ok);

        std::vector<SubmissionView> mine = helper.GetMySubmissions(transaction, *secrets, personId);
        ASSERT_EQ(mine.size(), 2u);
        EXPECT_EQ(mine[0].id, newer.submissionId);
        EXPECT_EQ(mine[1].id, older.submissionId);

        ASSERT_EQ(mine[0].dates.size(), 1u);
        EXPECT_EQ(mine[0].dates[0].state, kSubmissionDateWithdrawn);
        EXPECT_EQ(mine[0].rejectReason, DbSchema::kEventSubmissionsRejectReasonWithdrawn);

        const SubmissionView& view = mine[1];
        EXPECT_EQ(view.submitterNote, "Note for the curators");
        EXPECT_EQ(view.relationship, DbSchema::kEventSubmissionsRelationshipOther);
        EXPECT_FALSE(view.regularThing);
        EXPECT_EQ(view.rejectReason, DbSchema::kEventSubmissionsRejectReasonPast);
        EXPECT_EQ(view.messageToSubmitter, "That one's already happened.");
        ASSERT_EQ(view.dates.size(), 3u);
        EXPECT_EQ(view.dates[0].eventId, older.eventIds[0]);
        EXPECT_EQ(view.dates[0].state, kSubmissionDateListed);
        EXPECT_EQ(view.dates[1].state, kSubmissionDateNotListed);
        EXPECT_EQ(view.dates[2].state, kSubmissionDateWaiting);
        EXPECT_EQ(view.dates[2].title, "Sample Dance Night");
    });
}

TEST(SubmissionHelperTest, TheOwnerWithdrawsWhatIsStillPending) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheOwnerWithdrawsWhatIsStillPending", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction), 3), personId);
        ASSERT_TRUE(submitted.ok);
        ASSERT_TRUE(helper.ReviewDate(transaction, submitted.eventIds[0], ReviewAction::Approve,
                                      kCuratorId, "", {}).review.ok);

        WithdrawResult withdrawn = helper.Withdraw(transaction, submitted.submissionId, personId);
        ASSERT_TRUE(withdrawn.ok) << withdrawn.errorCode;
        EXPECT_EQ(withdrawn.withdrawnEventIds,
                  (std::vector<int64_t>{ submitted.eventIds[1], submitted.eventIds[2] }));

        // The approved date stays listed.
        EXPECT_EQ(Column(EventRow(transaction, db, submitted.eventIds[0]), DbSchema::kEventsStatus),
                  DbSchema::kEventsStatusApproved);
        for (size_t index : { 1u, 2u }) {
            KeyValueTable event = EventRow(transaction, db, submitted.eventIds[index]);
            EXPECT_EQ(Column(event, DbSchema::kEventsStatus), DbSchema::kEventsStatusRejected);
            EXPECT_EQ(Column(event, DbSchema::kEventsReviewedByPersonId), StringFromInt(personId));
            EXPECT_EQ(Column(event, DbSchema::kEventsReviewNotes), kReviewNoteWithdrawnBySubmitter);
        }
        KeyValueTable submission = SubmissionRow(transaction, db, submitted.submissionId);
        EXPECT_EQ(Column(submission, DbSchema::kEventSubmissionsRejectReason),
                  DbSchema::kEventSubmissionsRejectReasonWithdrawn);
        // Marked as told, so nothing emails about it later.
        EXPECT_FALSE(Column(submission, DbSchema::kEventSubmissionsDecisionNotifiedUs).empty());
        EXPECT_FALSE(helper.OnDateReviewed(transaction, submitted.eventIds[0]).has_value());

        EXPECT_EQ(helper.Withdraw(transaction, submitted.submissionId, personId).errorCode,
                  kSubmissionErrorNothingPending);
    });
}

TEST(SubmissionHelperTest, WithdrawKeepsACuratorsReason) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("WithdrawKeepsACuratorsReason", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction), 2), personId);
        ASSERT_TRUE(submitted.ok);
        SubmissionDecision decision{ std::string(DbSchema::kEventSubmissionsRejectReasonDuplicate), std::nullopt };
        ASSERT_TRUE(helper.ReviewDate(transaction, submitted.eventIds[0], ReviewAction::Reject,
                                      kCuratorId, "", decision).review.ok);

        ASSERT_TRUE(helper.Withdraw(transaction, submitted.submissionId, personId).ok);
        EXPECT_EQ(Column(SubmissionRow(transaction, db, submitted.submissionId),
                         DbSchema::kEventSubmissionsRejectReason),
                  DbSchema::kEventSubmissionsRejectReasonDuplicate);
        std::vector<SubmissionView> mine = helper.GetMySubmissions(transaction, *secrets, personId);
        ASSERT_EQ(mine.size(), 1u);
        EXPECT_EQ(mine[0].dates[0].state, kSubmissionDateNotListed);
        EXPECT_EQ(mine[0].dates[1].state, kSubmissionDateWithdrawn);
    });
}

// Someone else's submission, or one that doesn't exist, reads the same.
TEST(SubmissionHelperTest, OnlyTheOwnerCanWithdraw) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OnlyTheOwnerCanWithdraw", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        int64_t otherId = AddVerifiedPerson(transaction, db, "other@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction)), personId);
        ASSERT_TRUE(submitted.ok);

        EXPECT_EQ(helper.Withdraw(transaction, submitted.submissionId, otherId).errorCode,
                  kSubmissionErrorNotYours);
        EXPECT_EQ(helper.Withdraw(transaction, 999999, otherId).errorCode, kSubmissionErrorNotYours);
        EXPECT_EQ(Column(EventRow(transaction, db, submitted.eventIds[0]), DbSchema::kEventsStatus),
                  DbSchema::kEventsStatusPending);
    });
}

// --- PL5 3.2: an account merged into another ---

// The submitter's id isn't a foreign key, so honuware's merge leaves it on the
// account merged away. The person keeps their submissions all the same: even
// when the account that was kept is itself merged into a third.
TEST(SubmissionHelperTest, SubmissionsFollowAMergedAccount) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SubmissionsFollowAMergedAccount", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        TableHelpers::PhotoTest::EnsurePhotoSupport(transaction, db, DbSchema::kEventsTable);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        const int64_t firstId = AddVerifiedPerson(transaction, db, "first@example.com");
        const int64_t secondId = AddVerifiedPerson(transaction, db, "second@example.com");
        const int64_t thirdId = AddVerifiedPerson(transaction, db, "third@example.com");
        const int64_t otherId = AddVerifiedPerson(transaction, db, "other@example.com");
        SubmissionHelper helper(db);
        const SubmitResult toDecide =
            helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction)), firstId);
        const SubmitResult toWithdraw =
            helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction), 2), firstId);
        ASSERT_TRUE(toDecide.ok);
        ASSERT_TRUE(toWithdraw.ok);

        PersonMerge::PersonMergeHelper merger(db, PersonMerge::PersonMergeRules::Framework());
        ASSERT_TRUE(merger.Merge(transaction, secondId, firstId, std::nullopt).Ok());
        EXPECT_EQ(helper.GetMySubmissions(transaction, *secrets, secondId).size(), 2u);
        ASSERT_TRUE(merger.Merge(transaction, thirdId, secondId, std::nullopt).Ok());

        // "My submissions" and both limits' counts.
        EXPECT_EQ(helper.GetMySubmissions(transaction, *secrets, thirdId).size(), 2u);
        EXPECT_TRUE(helper.GetMySubmissions(transaction, *secrets, otherId).empty());
        EXPECT_EQ(TableHelpers::Events(db).CountPendingSubmittedBy(transaction, thirdId), 3);
        EXPECT_EQ(TableHelpers::EventSubmissions(db).CountSubmissionsSince(transaction, thirdId, 0), 2);

        // Theirs to change, and nobody else's.
        EXPECT_EQ(helper.Withdraw(transaction, toWithdraw.submissionId, otherId).errorCode,
                  kSubmissionErrorNotYours);
        EXPECT_EQ(helper.AttachFlyer(transaction, secrets, toWithdraw.submissionId, otherId,
                                     "jpeg", TableHelpers::PhotoTest::MakeTestJpeg(64, 48)).errorCode,
                  kSubmissionErrorNotYours);
        EXPECT_EQ(helper.AttachFlyer(transaction, secrets, toWithdraw.submissionId, thirdId,
                                     "jpeg", TableHelpers::PhotoTest::MakeTestJpeg(64, 48)).eventIds,
                  toWithdraw.eventIds);
        EXPECT_EQ(helper.RemoveFlyer(transaction, toWithdraw.submissionId, otherId).errorCode,
                  kSubmissionErrorNotYours);
        EXPECT_TRUE(helper.RemoveFlyer(transaction, toWithdraw.submissionId, thirdId).ok);
        EXPECT_TRUE(helper.Withdraw(transaction, toWithdraw.submissionId, thirdId).ok);

        // The decision email goes to the address still in use.
        const SubmissionReviewResult review = helper.ReviewSubmission(
            transaction, toDecide.submissionId, ReviewAction::Approve, kCuratorId, "", {});
        ASSERT_TRUE(review.notice.has_value());
        EXPECT_EQ(review.notice->recipientEmail, "third@example.com");
    });
}

// --- CM3: the video link and the flyer ---

TEST(SubmissionHelperTest, AVideoLinkIsStoredCanonicalOnEachDate) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AVideoLinkIsStoredCanonicalOnEachDate", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        SubmissionRequest request = MakeRequest(NowUs(transaction), 2);
        request.videoUrl = " https://youtu.be/dQw4w9WgXcQ?t=42 ";
        SubmitResult submitted = helper.Submit(transaction, *secrets, request, personId);
        ASSERT_TRUE(submitted.ok) << submitted.errorCode;
        for (int64_t eventId : submitted.eventIds) {
            EXPECT_EQ(Column(EventRow(transaction, db, eventId), DbSchema::kEventsVideoUrl),
                      "https://www.youtube.com/watch?v=dQw4w9WgXcQ");
        }

        // None given, none stored.
        SubmitResult plain = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction)), personId);
        ASSERT_TRUE(plain.ok) << plain.errorCode;
        EXPECT_EQ(Column(EventRow(transaction, db, plain.eventIds[0]), DbSchema::kEventsVideoUrl), "");
    });
}

TEST(SubmissionHelperTest, ABadVideoLinkNamesTheField) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ABadVideoLinkNamesTheField", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        for (const auto& [link, errorCode] : {
                 std::pair<std::string_view, std::string_view>{ "https://www.youtube.com/playlist?list=PL1", kVideoErrorBadUrl },
                 std::pair<std::string_view, std::string_view>{ "https://www.tiktok.com/@someone/video/1", kVideoErrorHostNotSupported } }) {
            SubmissionRequest request = MakeRequest(NowUs(transaction));
            request.videoUrl = std::string(link);
            SubmitResult result = helper.Submit(transaction, *secrets, request, personId);
            EXPECT_FALSE(result.ok) << link;
            EXPECT_EQ(result.errorCode, errorCode) << link;
            EXPECT_EQ(result.errorField, "video_url") << link;
            EXPECT_FALSE(result.errorMessage.empty()) << link;
        }
        // Nothing was written.
        EXPECT_TRUE(helper.GetMySubmissions(transaction, *secrets, personId).empty());
    });
}

TEST(SubmissionHelperTest, AFlyerGoesOnEveryPendingDate) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AFlyerGoesOnEveryPendingDate", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        TableHelpers::PhotoTest::EnsurePhotoSupport(transaction, db, DbSchema::kEventsTable);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction), 3), personId);
        ASSERT_TRUE(submitted.ok);
        // A decided date keeps what it has.
        ASSERT_TRUE(helper.ReviewDate(transaction, submitted.eventIds[0], ReviewAction::Approve,
                                      kCuratorId, "", {}).review.ok);

        FlyerResult flyer = helper.AttachFlyer(transaction, secrets, submitted.submissionId, personId,
                                               "jpeg", TableHelpers::PhotoTest::MakeTestJpeg(64, 48));
        ASSERT_TRUE(flyer.ok) << flyer.errorCode << ": " << flyer.errorMessage;
        EXPECT_EQ(flyer.eventIds, (std::vector<int64_t>{ submitted.eventIds[1], submitted.eventIds[2] }));
        Images::ImageHelper images(db);
        EXPECT_FALSE(images.HasPhoto(transaction, DbSchema::kEventsTable, submitted.eventIds[0]));
        EXPECT_TRUE(images.HasPhoto(transaction, DbSchema::kEventsTable, submitted.eventIds[1]));
        EXPECT_TRUE(images.HasPhoto(transaction, DbSchema::kEventsTable, submitted.eventIds[2]));

        // A second flyer replaces the first.
        ASSERT_TRUE(helper.AttachFlyer(transaction, secrets, submitted.submissionId, personId,
                                       "jpeg", TableHelpers::PhotoTest::MakeTestJpeg(32, 24)).ok);
        EXPECT_EQ(images.GetPhotoDimensions(transaction, DbSchema::kEventsTable, submitted.eventIds[1]).width, 32);
    });
}

// CM3 §5.7: "My submissions" says which dates have a photo and a video. A
// photo the date only borrows from its venue isn't the date's own.
TEST(SubmissionHelperTest, MySubmissionsSayWhichDatesHaveAPhotoAndAVideo) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("MySubmissionsSayWhichDatesHaveAPhotoAndAVideo", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, db);
        TableHelpers::PhotoTest::EnsurePhotoSupport(transaction, db, DbSchema::kEventsTable);
        TableHelpers::PhotoTest::AttachTestPhoto(transaction, db, DbSchema::kVenuesTable, world.venueOne);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);

        SubmissionRequest request = MakeRequest(NowUs(transaction), 2);
        request.venueId = world.venueOne;
        request.videoUrl = "https://vimeo.com/76979871";
        SubmitResult submitted = helper.Submit(transaction, *secrets, request, personId);
        ASSERT_TRUE(submitted.ok) << submitted.errorCode;
        // Before the flyer: the venue has a photo, the dates don't.
        std::vector<SubmissionView> mine = helper.GetMySubmissions(transaction, *secrets, personId);
        ASSERT_EQ(mine.size(), 1u);
        ASSERT_EQ(mine[0].dates.size(), 2u);
        for (const SubmissionDateView& date : mine[0].dates) {
            EXPECT_FALSE(date.hasPhoto) << date.eventId;
            ASSERT_TRUE(date.video.has_value()) << date.eventId;
            EXPECT_EQ(date.video->provider, kVideoProviderVimeo);
            EXPECT_EQ(date.video->id, "76979871");
        }

        // The first date is decided, so the flyer goes on the second only.
        ASSERT_TRUE(helper.ReviewDate(transaction, submitted.eventIds[0], ReviewAction::Approve,
                                      kCuratorId, "", {}).review.ok);
        ASSERT_TRUE(helper.AttachFlyer(transaction, secrets, submitted.submissionId, personId,
                                       "jpeg", TableHelpers::PhotoTest::MakeTestJpeg(64, 48)).ok);
        mine = helper.GetMySubmissions(transaction, *secrets, personId);
        ASSERT_EQ(mine[0].dates.size(), 2u);
        EXPECT_EQ(mine[0].dates[0].eventId, submitted.eventIds[0]);
        EXPECT_FALSE(mine[0].dates[0].hasPhoto);
        EXPECT_TRUE(mine[0].dates[1].hasPhoto);

        // No link, no video.
        ASSERT_TRUE(helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction) + kUsPerHour), personId).ok);
        mine = helper.GetMySubmissions(transaction, *secrets, personId);
        ASSERT_EQ(mine.size(), 2u);
        EXPECT_FALSE(mine[0].dates[0].video.has_value());
        EXPECT_FALSE(mine[0].dates[0].hasPhoto);
    });
}

TEST(SubmissionHelperTest, AFlyerIsRefusedWithoutWritingAnything) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AFlyerIsRefusedWithoutWritingAnything", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        TableHelpers::PhotoTest::EnsurePhotoSupport(transaction, db, DbSchema::kEventsTable);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        int64_t otherId = AddVerifiedPerson(transaction, db, "other@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction)), personId);
        ASSERT_TRUE(submitted.ok);
        const std::vector<char> jpeg = TableHelpers::PhotoTest::MakeTestJpeg(64, 48);
        auto attach = [&](int64_t submissionId, int64_t who, std::string_view type,
                          const std::vector<char>& bytes) {
            return helper.AttachFlyer(transaction, secrets, submissionId, who, type, bytes).errorCode;
        };

        EXPECT_EQ(attach(submitted.submissionId, otherId, "jpeg", jpeg), kSubmissionErrorNotYours);
        EXPECT_EQ(attach(999999, personId, "jpeg", jpeg), kSubmissionErrorNotYours);
        // Never a vector from a stranger, even a real one.
        const std::string svg = R"(<svg xmlns="http://www.w3.org/2000/svg" width="4" height="4"/>)";
        EXPECT_EQ(attach(submitted.submissionId, personId, "svg", std::vector<char>(svg.begin(), svg.end())),
                  kSubmissionErrorBadImageType);
        EXPECT_EQ(attach(submitted.submissionId, personId, "gif", jpeg), kSubmissionErrorBadImageType);
        EXPECT_EQ(attach(submitted.submissionId, personId, "jpeg", {}), kSubmissionErrorBadImage);
        const std::string junk = "not an image at all";
        EXPECT_EQ(attach(submitted.submissionId, personId, "jpeg", std::vector<char>(junk.begin(), junk.end())),
                  kSubmissionErrorBadImage);
        secrets->AddSecret(transaction, Secrets::kImageMaxUploadBytes, StringFromInt(static_cast<int64_t>(jpeg.size()) - 1));
        EXPECT_EQ(attach(submitted.submissionId, personId, "jpeg", jpeg), kSubmissionErrorImageTooLarge);
        EXPECT_FALSE(Images::ImageHelper(db).HasPhoto(transaction, DbSchema::kEventsTable, submitted.eventIds[0]));

        // Once nothing is pending, there's nowhere for it to go.
        ASSERT_TRUE(helper.Withdraw(transaction, submitted.submissionId, personId).ok);
        secrets->AddSecret(transaction, Secrets::kImageMaxUploadBytes, "10000000");
        EXPECT_EQ(attach(submitted.submissionId, personId, "jpeg", jpeg), kSubmissionErrorNothingPending);
    });
}

// CM3 Phase 2 §11 — "Remove the flyer", the undo of AttachFlyer.
TEST(SubmissionHelperTest, RemovingTheFlyerTakesItOffThePendingDatesOnly) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("RemovingTheFlyerTakesItOffThePendingDatesOnly", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        TableHelpers::PhotoTest::EnsurePhotoSupport(transaction, db, DbSchema::kEventsTable);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction), 3), personId);
        ASSERT_TRUE(submitted.ok);
        ASSERT_TRUE(helper.AttachFlyer(transaction, secrets, submitted.submissionId, personId,
                                       "jpeg", TableHelpers::PhotoTest::MakeTestJpeg(64, 48)).ok);
        // Approved after the flyer went on: the decided date keeps it.
        ASSERT_TRUE(helper.ReviewDate(transaction, submitted.eventIds[0], ReviewAction::Approve,
                                      kCuratorId, "", {}).review.ok);

        FlyerResult removed = helper.RemoveFlyer(transaction, submitted.submissionId, personId);
        ASSERT_TRUE(removed.ok) << removed.errorCode;
        EXPECT_EQ(removed.eventIds, (std::vector<int64_t>{ submitted.eventIds[1], submitted.eventIds[2] }));
        Images::ImageHelper images(db);
        EXPECT_TRUE(images.HasPhoto(transaction, DbSchema::kEventsTable, submitted.eventIds[0]));
        EXPECT_FALSE(images.HasPhoto(transaction, DbSchema::kEventsTable, submitted.eventIds[1]));
        EXPECT_FALSE(images.HasPhoto(transaction, DbSchema::kEventsTable, submitted.eventIds[2]));

        // Again, with nothing there: still fine, nothing changes.
        FlyerResult again = helper.RemoveFlyer(transaction, submitted.submissionId, personId);
        EXPECT_TRUE(again.ok) << again.errorCode;
        EXPECT_TRUE(again.eventIds.empty());

        // And it can go back on: add, replace, remove and add again all work.
        ASSERT_TRUE(helper.AttachFlyer(transaction, secrets, submitted.submissionId, personId,
                                       "jpeg", TableHelpers::PhotoTest::MakeTestJpeg(32, 24)).ok);
        EXPECT_TRUE(images.HasPhoto(transaction, DbSchema::kEventsTable, submitted.eventIds[1]));
    });
}

TEST(SubmissionHelperTest, RemovingTheFlyerChecksWhoseItIsAndThatSomethingIsWaiting) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("RemovingTheFlyerChecksWhoseItIsAndThatSomethingIsWaiting", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        TableHelpers::PhotoTest::EnsurePhotoSupport(transaction, db, DbSchema::kEventsTable);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        int64_t otherId = AddVerifiedPerson(transaction, db, "other@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction)), personId);
        ASSERT_TRUE(submitted.ok);
        ASSERT_TRUE(helper.AttachFlyer(transaction, secrets, submitted.submissionId, personId,
                                       "jpeg", TableHelpers::PhotoTest::MakeTestJpeg(64, 48)).ok);

        EXPECT_EQ(helper.RemoveFlyer(transaction, submitted.submissionId, otherId).errorCode,
                  kSubmissionErrorNotYours);
        EXPECT_EQ(helper.RemoveFlyer(transaction, 999999, personId).errorCode, kSubmissionErrorNotYours);
        // Someone else's attempt took nothing off.
        EXPECT_TRUE(Images::ImageHelper(db).HasPhoto(transaction, DbSchema::kEventsTable, submitted.eventIds[0]));

        ASSERT_TRUE(helper.Withdraw(transaction, submitted.submissionId, personId).ok);
        EXPECT_EQ(helper.RemoveFlyer(transaction, submitted.submissionId, personId).errorCode,
                  kSubmissionErrorNothingPending);
    });
}

// --- The curator's side and the decision email ---

TEST(SubmissionHelperTest, TheNoticeComesOnceAfterTheLastPendingDate) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheNoticeComesOnceAfterTheLastPendingDate", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction), 3), personId);
        ASSERT_TRUE(submitted.ok);

        DateReviewResult first = helper.ReviewDate(transaction, submitted.eventIds[0],
                                                   ReviewAction::Approve, kCuratorId, "", {});
        ASSERT_TRUE(first.review.ok);
        EXPECT_FALSE(first.notice.has_value());
        SubmissionDecision decision{ std::string(DbSchema::kEventSubmissionsRejectReasonMissingDetails),
                                     std::string("Which room is it in?") };
        DateReviewResult second = helper.ReviewDate(transaction, submitted.eventIds[1],
                                                    ReviewAction::Reject, kCuratorId, "", decision);
        ASSERT_TRUE(second.review.ok);
        EXPECT_FALSE(second.notice.has_value());
        EXPECT_FALSE(helper.OnDateReviewed(transaction, submitted.eventIds[1]).has_value());

        DateReviewResult last = helper.ReviewDate(transaction, submitted.eventIds[2],
                                                  ReviewAction::Approve, kCuratorId, "", {});
        ASSERT_TRUE(last.notice.has_value());
        const DecisionNotice& notice = *last.notice;
        EXPECT_EQ(notice.submissionId, submitted.submissionId);
        EXPECT_EQ(notice.recipientEmail, "submitter@example.com");
        EXPECT_EQ(notice.recipientFirstName, "Sam");
        EXPECT_EQ(notice.rejectReason, DbSchema::kEventSubmissionsRejectReasonMissingDetails);
        EXPECT_EQ(notice.messageToSubmitter, "Which room is it in?");
        ASSERT_EQ(notice.dates.size(), 3u);
        EXPECT_EQ(notice.dates[0].status, DbSchema::kEventsStatusApproved);
        EXPECT_EQ(notice.dates[1].status, DbSchema::kEventsStatusRejected);
        EXPECT_EQ(notice.dates[2].status, DbSchema::kEventsStatusApproved);
        EXPECT_FALSE(Column(SubmissionRow(transaction, db, submitted.submissionId),
                            DbSchema::kEventSubmissionsDecisionNotifiedUs).empty());

        // Claimed: a later correction doesn't send a second email.
        DateReviewResult correction = helper.ReviewDate(transaction, submitted.eventIds[0],
                                                        ReviewAction::Reject, kCuratorId, "", {});
        ASSERT_TRUE(correction.review.ok);
        EXPECT_FALSE(correction.notice.has_value());
        EXPECT_FALSE(helper.OnDateReviewed(transaction, submitted.eventIds[2]).has_value());
    });
}

// A date from a feed or typed in by a curator has no submission: the reason and
// message have nowhere to go, and there is no one to email.
TEST(SubmissionHelperTest, EventsFromElsewhereHaveNoNotice) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("EventsFromElsewhereHaveNoNotice", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        int64_t eventId = AddApprovedEvent(transaction, db, "Sample Event", NowUs(transaction) + kUsPerDay,
                                           std::nullopt, DbSchema::kEventsStatusPending);
        SubmissionHelper helper(db);
        SubmissionDecision decision{ std::string(DbSchema::kEventSubmissionsRejectReasonSpam),
                                     std::string("Not for us.") };
        DateReviewResult result = helper.ReviewDate(transaction, eventId, ReviewAction::Reject,
                                                    kCuratorId, "", decision);
        ASSERT_TRUE(result.review.ok) << result.review.errorCode;
        EXPECT_FALSE(result.notice.has_value());
        EXPECT_FALSE(helper.OnDateReviewed(transaction, eventId).has_value());
        EXPECT_EQ(helper.ReviewDate(transaction, 999999, ReviewAction::Approve, kCuratorId, "", {})
                      .review.errorCode,
                  kEventErrorNotFound);
    });
}

TEST(SubmissionHelperTest, TheDecisionIsValidated) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheDecisionIsValidated", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction)), personId);
        ASSERT_TRUE(submitted.ok);
        const int64_t eventId = submitted.eventIds[0];

        SubmissionDecision onApproval{ std::string(DbSchema::kEventSubmissionsRejectReasonPast), std::nullopt };
        EXPECT_EQ(helper.ReviewDate(transaction, eventId, ReviewAction::Approve, kCuratorId, "", onApproval)
                      .review.errorCode,
                  kSubmissionErrorBadReason);
        // `withdrawn` and `expired` are the system's, not a curator's.
        SubmissionDecision systemReason{ std::string(DbSchema::kEventSubmissionsRejectReasonWithdrawn), std::nullopt };
        EXPECT_EQ(helper.ReviewDate(transaction, eventId, ReviewAction::Reject, kCuratorId, "", systemReason)
                      .review.errorCode,
                  kSubmissionErrorBadReason);
        SubmissionDecision longMessage{ "", std::string(2001, 'a') };
        EXPECT_EQ(helper.ReviewSubmission(transaction, submitted.submissionId, ReviewAction::Reject,
                                          kCuratorId, "", longMessage).errorCode,
                  kSubmissionErrorFieldTooLong);
        EXPECT_EQ(Column(EventRow(transaction, db, eventId), DbSchema::kEventsStatus),
                  DbSchema::kEventsStatusPending);
    });
}

TEST(SubmissionHelperTest, ReviewSubmissionDecidesEveryPendingDate) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ReviewSubmissionDecidesEveryPendingDate", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction), 3), personId);
        ASSERT_TRUE(submitted.ok);
        ASSERT_TRUE(helper.ReviewDate(transaction, submitted.eventIds[0], ReviewAction::Approve,
                                      kCuratorId, "", {}).review.ok);

        SubmissionDecision decision{ std::string(DbSchema::kEventSubmissionsRejectReasonNotAFit),
                                     std::string("Thanks anyway!") };
        SubmissionReviewResult result = helper.ReviewSubmission(
            transaction, submitted.submissionId, ReviewAction::Reject, kCuratorId, "group note", decision);
        ASSERT_TRUE(result.ok) << result.errorCode;
        EXPECT_EQ(result.decidedEventIds,
                  (std::vector<int64_t>{ submitted.eventIds[1], submitted.eventIds[2] }));
        EXPECT_EQ(Column(EventRow(transaction, db, submitted.eventIds[0]), DbSchema::kEventsStatus),
                  DbSchema::kEventsStatusApproved);
        KeyValueTable rejected = EventRow(transaction, db, submitted.eventIds[2]);
        EXPECT_EQ(Column(rejected, DbSchema::kEventsStatus), DbSchema::kEventsStatusRejected);
        EXPECT_EQ(Column(rejected, DbSchema::kEventsReviewNotes), "group note");
        EXPECT_EQ(Column(rejected, DbSchema::kEventsReviewedByPersonId), StringFromInt(kCuratorId));
        ASSERT_TRUE(result.notice.has_value());
        EXPECT_EQ(result.notice->rejectReason, DbSchema::kEventSubmissionsRejectReasonNotAFit);
        EXPECT_EQ(result.notice->messageToSubmitter, "Thanks anyway!");

        EXPECT_EQ(helper.ReviewSubmission(transaction, submitted.submissionId, ReviewAction::Approve,
                                          kCuratorId, "", {}).errorCode,
                  kSubmissionErrorNothingPending);
        EXPECT_EQ(helper.ReviewSubmission(transaction, 999999, ReviewAction::Approve, kCuratorId, "", {})
                      .errorCode,
                  kSubmissionErrorNotFound);
    });
}

// The account is gone: the claim is taken, so nothing tries to email it again.
TEST(SubmissionHelperTest, ADeletedAccountGetsNoNotice) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ADeletedAccountGetsNoNotice", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction)), personId);
        ASSERT_TRUE(submitted.ok);
        TableHelpers::People(db).DeletePerson(transaction, personId);

        SubmissionReviewResult result = helper.ReviewSubmission(
            transaction, submitted.submissionId, ReviewAction::Approve, kCuratorId, "", {});
        ASSERT_TRUE(result.ok);
        EXPECT_FALSE(result.notice.has_value());
        EXPECT_FALSE(Column(SubmissionRow(transaction, db, submitted.submissionId),
                            DbSchema::kEventSubmissionsDecisionNotifiedUs).empty());
    });
}

TEST(SubmissionHelperTest, SendDecisionNoticeSendsTheEmail) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("SendDecisionNoticeSendsTheEmail", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction), 2), personId);
        ASSERT_TRUE(submitted.ok);
        SubmissionReviewResult result = helper.ReviewSubmission(
            transaction, submitted.submissionId, ReviewAction::Approve, kCuratorId, "", {});
        ASSERT_TRUE(result.notice.has_value());

        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        EXPECT_TRUE(helper.SendDecisionNotice(transaction, *secrets, mail, *result.notice));
        ASSERT_EQ(mail->GetMessages().size(), 1u);
        const ::Mail::MailMessage& message = mail->GetMessages()[0];
        ASSERT_EQ(message.GetTo().size(), 1u);
        EXPECT_EQ(message.GetTo()[0].address, "submitter@example.com");
        EXPECT_EQ(message.GetTo()[0].name, "Sam Sample");
        EXPECT_EQ(message.GetSubject(), "Your event is listed: Sample Dance Night");
        EXPECT_FALSE(Column(SubmissionRow(transaction, db, submitted.submissionId),
                            DbSchema::kEventSubmissionsDecisionNotifiedUs).empty());
    });
}

// A failed send never fails the review: it leaves an admin alert and releases
// the claim, so the next decision tries again.
TEST(SubmissionHelperTest, AFailedSendAlertsAndReleasesTheClaim) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AFailedSendAlertsAndReleasesTheClaim", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        SubmitResult submitted = helper.Submit(transaction, *secrets, MakeRequest(NowUs(transaction)), personId);
        ASSERT_TRUE(submitted.ok);
        SubmissionReviewResult result = helper.ReviewSubmission(
            transaction, submitted.submissionId, ReviewAction::Approve, kCuratorId, "", {});
        ASSERT_TRUE(result.notice.has_value());

        ::Mail::MailHelperPtr failing = std::make_shared<FailingMailHelper>();
        EXPECT_FALSE(helper.SendDecisionNotice(transaction, *secrets, failing, *result.notice));
        EXPECT_TRUE(Column(SubmissionRow(transaction, db, submitted.submissionId),
                           DbSchema::kEventSubmissionsDecisionNotifiedUs).empty());
        const std::string alertStart = "Event submission #" + StringFromInt(submitted.submissionId) + ":";
        size_t alerts = 0;
        for (const KeyValueTable& alert : TableHelpers::AdminAlerts(db).GetAdminAlertsSince(transaction, 0)) {
            const std::string description = Column(alert, DbSchema::kAdminAlertsDescription);
            if (description.rfind(alertStart, 0) == 0) {
                ++alerts;
                EXPECT_NE(description.find("smtp unavailable"), std::string::npos) << description;
            }
        }
        EXPECT_EQ(alerts, 1u);

        // Released: the next look claims it again. No mail helper at all is a
        // failure too.
        std::optional<DecisionNotice> again = helper.OnDateReviewed(transaction, submitted.eventIds[0]);
        ASSERT_TRUE(again.has_value());
        EXPECT_FALSE(helper.SendDecisionNotice(transaction, *secrets, nullptr, *again));
        EXPECT_TRUE(Column(SubmissionRow(transaction, db, submitted.submissionId),
                           DbSchema::kEventSubmissionsDecisionNotifiedUs).empty());
    });
}

// --- EV7: 18+ submissions ---

TEST(SubmissionHelperTest, AdultIsTheBoxOrTheVenueOnEveryDate) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AdultSubmission", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        World world = MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        const int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        TableHelpers::VenueProfiles(db).AddProfile(transaction, {
            { std::string(DbSchema::kVenueProfilesVenueId), StringFromInt(world.venueTwo) },
            { std::string(DbSchema::kVenueProfilesSlug), "venue-two" },
            { std::string(DbSchema::kVenueProfilesAdult), "true" } });

        SubmissionHelper helper(db);
        auto submit = [&](bool ticked, int64_t venueId) {
            SubmissionRequest request = MakeRequest(NowUs(transaction), 2);
            request.adult = ticked;
            request.venueId = venueId;
            return helper.Submit(transaction, *secrets, request, personId);
        };
        auto expectAdult = [&](const SubmitResult& result, const std::string& adult) {
            ASSERT_TRUE(result.ok) << result.errorCode;
            ASSERT_EQ(result.eventIds.size(), 2u);
            for (int64_t id : result.eventIds) {
                EXPECT_EQ(Column(EventRow(transaction, db, id), DbSchema::kEventsAdult), adult);
            }
        };
        const SubmitResult plain = submit(false, world.venueOne);
        expectAdult(plain, "f");
        expectAdult(submit(true, world.venueOne), "t");
        expectAdult(submit(false, world.venueTwo), "t");

        // "My submissions" says which are; a date put in an 18+ series is too.
        const int64_t seriesId = TableHelpers::Series(db).AddSeries(transaction, {
            { std::string(DbSchema::kSeriesTitle), "Rope Nights" },
            { std::string(DbSchema::kSeriesSlug), "rope-nights" },
            { std::string(DbSchema::kSeriesAdult), "true" } });
        TableHelpers::Events(db).UpdateEvent(transaction, plain.eventIds[0], {
            { std::string(DbSchema::kEventsSeriesId), StringFromInt(seriesId) } });
        int adultDates = 0;
        for (const SubmissionView& view : helper.GetMySubmissions(transaction, *secrets, personId)) {
            for (const SubmissionDateView& date : view.dates) adultDates += date.adult ? 1 : 0;
        }
        EXPECT_EQ(adultDates, 5);
    });
}

// Break-it B1: an approved 18+ date has no page while the site doesn't list 18+
// events, so "My submissions" doesn't call it listed.
TEST(SubmissionHelperTest, AnApprovedAdultDateIsNotShownWhileAdultEventsAreOff) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AdultDateNotShown", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        SaveAdultEventSettings(*secrets, transaction, { false });
        const int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        // Three dates: 18+ and approved, approved in an 18+ series, 18+ and waiting.
        SubmissionRequest request = MakeRequest(NowUs(transaction), 3);
        request.adult = true;
        const SubmitResult sent = helper.Submit(transaction, *secrets, request, personId);
        ASSERT_TRUE(sent.ok) << sent.errorCode;
        const int64_t seriesId = TableHelpers::Series(db).AddSeries(transaction, {
            { std::string(DbSchema::kSeriesTitle), "Rope Nights" },
            { std::string(DbSchema::kSeriesSlug), "rope-nights" },
            { std::string(DbSchema::kSeriesAdult), "true" } });
        TableHelpers::Events events(db);
        events.UpdateEvent(transaction, sent.eventIds[0], {
            { std::string(DbSchema::kEventsStatus), std::string(DbSchema::kEventsStatusApproved) } });
        events.UpdateEvent(transaction, sent.eventIds[1], {
            { std::string(DbSchema::kEventsStatus), std::string(DbSchema::kEventsStatusApproved) },
            { std::string(DbSchema::kEventsAdult), "false" },
            { std::string(DbSchema::kEventsSeriesId), StringFromInt(seriesId) } });
        // And one that isn't 18+, which the setting never touches.
        const SubmitResult plain = helper.Submit(
            transaction, *secrets, MakeRequest(NowUs(transaction)), personId);
        ASSERT_TRUE(plain.ok) << plain.errorCode;
        events.UpdateEvent(transaction, plain.eventIds[0], {
            { std::string(DbSchema::kEventsStatus), std::string(DbSchema::kEventsStatusApproved) } });

        auto stateOf = [&](int64_t eventId) {
            for (const SubmissionView& view : helper.GetMySubmissions(transaction, *secrets, personId)) {
                for (const SubmissionDateView& date : view.dates) {
                    if (date.eventId == eventId) return date.state;
                }
            }
            return std::string();
        };
        EXPECT_EQ(stateOf(sent.eventIds[0]), kSubmissionDateNotShown);
        EXPECT_EQ(stateOf(sent.eventIds[1]), kSubmissionDateNotShown);
        EXPECT_EQ(stateOf(sent.eventIds[2]), kSubmissionDateWaiting);
        EXPECT_EQ(stateOf(plain.eventIds[0]), kSubmissionDateListed);

        SaveAdultEventSettings(*secrets, transaction, { true });
        EXPECT_EQ(stateOf(sent.eventIds[0]), kSubmissionDateListed);
        EXPECT_EQ(stateOf(sent.eventIds[1]), kSubmissionDateListed);
    });
}

// Break-it B2: the decision email follows the setting, as it stands when it's sent.
TEST(SubmissionHelperTest, TheDecisionEmailLinksAnAdultDateOnlyWhileTheyAreListed) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DecisionEmailAdult", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        MakeWorld(transaction, db);
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        const int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionHelper helper(db);
        SubmissionRequest request = MakeRequest(NowUs(transaction));
        request.adult = true;
        const SubmitResult sent = helper.Submit(transaction, *secrets, request, personId);
        ASSERT_TRUE(sent.ok) << sent.errorCode;
        const SubmissionReviewResult result = helper.ReviewSubmission(
            transaction, sent.submissionId, ReviewAction::Approve, kCuratorId, "", {});
        ASSERT_TRUE(result.notice.has_value());

        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        const std::string link = "events/" + StringFromInt(sent.eventIds[0]) + "\"";
        SaveAdultEventSettings(*secrets, transaction, { false });
        EXPECT_TRUE(helper.SendDecisionNotice(transaction, *secrets, mail, *result.notice));
        SaveAdultEventSettings(*secrets, transaction, { true });
        EXPECT_TRUE(helper.SendDecisionNotice(transaction, *secrets, mail, *result.notice));
        ASSERT_EQ(mail->GetMessages().size(), 2u);
        const ::Mail::MailMessage& off = mail->GetMessages()[0];
        EXPECT_EQ(off.GetSubject(), "Your event was approved: Sample Dance Night");
        EXPECT_EQ(off.GetBodyHtml().find(link), std::string::npos);
        EXPECT_EQ(off.GetBodyHtml().find("on the calendar now"), std::string::npos);
        const ::Mail::MailMessage& on = mail->GetMessages()[1];
        EXPECT_EQ(on.GetSubject(), "Your event is listed: Sample Dance Night");
        EXPECT_NE(on.GetBodyHtml().find(link), std::string::npos);
    });
}

TEST(SubmissionHelperTest, PossibleDuplicatesLeaveOutAdultEvents) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DuplicatesLeaveOutAdult", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        SaveAdultEventSettings(*secrets, transaction, { true });  // even while listed
        const int64_t personId = AddVerifiedPerson(transaction, db, "submitter@example.com");
        SubmissionRequest request = MakeRequest(NowUs(transaction));
        request.adult = true;
        const int64_t startsAtUs = request.dates[0].startsAtUs;
        const int64_t plain = AddApprovedEvent(transaction, db, request.title, startsAtUs, std::nullopt);
        const int64_t adult = AddApprovedEvent(transaction, db, request.title, startsAtUs, std::nullopt);
        TableHelpers::Events(db).UpdateEvent(transaction, adult, {
            { std::string(DbSchema::kEventsAdult), "true" } });

        const SubmitResult result = SubmissionHelper(db).Submit(transaction, *secrets, request, personId);
        ASSERT_TRUE(result.ok) << result.errorCode;
        ASSERT_EQ(result.possibleDuplicates.size(), 1u);
        EXPECT_EQ(result.possibleDuplicates[0].eventId, plain);
    });
}

}  // namespace
}  // namespace Events
