#include "business_logic/feedback/claim_helper.h"

#include <string>

#include <gtest/gtest.h>

#include "business_logic/app_secret_keys.h"
#include "business_logic/feedback/feedback_test_support.h"
#include "db_schema/listing_claims.h"
#include "sql_util/table_helpers/listing_claims.h"
#include "sql_util/table_helpers/listing_test_support.h"
#include "test/src/util/database_test_helper.h"
#include "util/mail/mail_helper_test_util.h"
#include "util/secrets/secrets_helper.h"
#include "util/types.h"

// CM1 §3.4 — "this is mine": who may claim what, the claimant's own changes,
// and a curator's decision with its email.
namespace Feedback {
namespace {

constexpr FeedbackDomains kEventsOnly{ true, false };
constexpr FeedbackDomains kGuideOnly{ false, true };
constexpr FeedbackDomains kBoth{ true, true };

ClaimRequest MakeClaim(std::string_view targetType, int64_t targetId) {
    ClaimRequest request;
    request.targetType = std::string(targetType);
    request.targetId = targetId;
    request.relationship = "owner";
    request.howToVerify = "Call the bar and ask for Olive.";
    return request;
}

std::string ClaimColumn(Transaction& transaction, DatabaseHelper db, int64_t claimId, std::string_view column) {
    const KeyValueTable row = TableHelpers::ListingClaims(db).GetById(transaction, claimId);
    auto it = row.find(std::string(column));
    return it == row.end() ? std::string() : it->second;
}

TEST(ClaimHelperTest, AClaimNeedsAConfirmedEmailAndAClaimableListing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AClaimNeedsAConfirmedEmailAndAClaimableListing", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t unconfirmedId = ListingTest::AddPerson(transaction, db, "unconfirmed@example.com");
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        ClaimHelper helper(db);

        EXPECT_EQ(helper.Submit(transaction, 999999999, MakeClaim("venue", listings.venueId)).errorCode,
                  kFeedbackErrorSignInRequired);
        EXPECT_EQ(helper.Submit(transaction, unconfirmedId, MakeClaim("venue", listings.venueId)).errorCode,
                  kFeedbackErrorEmailNotConfirmed);
        // OQ5: venues, organizations, service listings and series only.
        EXPECT_EQ(helper.Submit(transaction, ownerId, MakeClaim("place", listings.placeId)).errorCode, kFeedbackErrorBadTarget);
        EXPECT_EQ(helper.Submit(transaction, ownerId, MakeClaim("guide_page", listings.guidePageId)).errorCode, kFeedbackErrorBadTarget);
        EXPECT_EQ(helper.Submit(transaction, ownerId, MakeClaim("event", listings.eventId)).errorCode, kFeedbackErrorBadTarget);
        EXPECT_EQ(helper.Submit(transaction, ownerId, MakeClaim("venue", 999999999)).errorCode, kFeedbackErrorBadTarget);

        ClaimRequest noRelationship = MakeClaim("venue", listings.venueId);
        noRelationship.relationship = " ";
        FeedbackResult missing = helper.Submit(transaction, ownerId, noRelationship);
        EXPECT_EQ(missing.errorCode, kFeedbackErrorRequired);
        EXPECT_EQ(missing.errorField, "relationship");
        ClaimRequest boss = MakeClaim("venue", listings.venueId);
        boss.relationship = "boss";
        EXPECT_EQ(helper.Submit(transaction, ownerId, boss).errorCode, kFeedbackErrorBadValue);
        ClaimRequest essay = MakeClaim("venue", listings.venueId);
        essay.howToVerify = std::string(kClaimHowToVerifyMaxLength + 1, 'a');
        FeedbackResult tooLong = helper.Submit(transaction, ownerId, essay);
        EXPECT_EQ(tooLong.errorCode, kFeedbackErrorTooLong);
        EXPECT_EQ(tooLong.errorField, "how_to_verify");

        const std::pair<std::string_view, int64_t> claimable[] = {
            { "venue", listings.venueId },
            { "organization", listings.organizationId },
            { "service_listing", listings.serviceListingId },
            { "series", listings.seriesId },
        };
        for (const auto& [type, id] : claimable) {
            ClaimRequest request = MakeClaim(type, id);
            request.relationship = " manager ";
            request.howToVerify = "  Ask at the door.  ";
            FeedbackResult claimed = helper.Submit(transaction, ownerId, request);
            ASSERT_TRUE(claimed.ok) << type << " " << claimed.errorCode;
            EXPECT_EQ(ClaimColumn(transaction, db, claimed.id, ColumnFor(*ParseTargetType(type))), StringFromInt(id));
            EXPECT_EQ(ClaimColumn(transaction, db, claimed.id, DbSchema::kListingClaimsStatus), "pending");
            EXPECT_EQ(ClaimColumn(transaction, db, claimed.id, DbSchema::kListingClaimsRelationship), "manager");
            EXPECT_EQ(ClaimColumn(transaction, db, claimed.id, DbSchema::kListingClaimsHowToVerify), "Ask at the door.");
        }
    });
}

TEST(ClaimHelperTest, OneLiveClaimPerPersonPerListing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("OneLiveClaimPerPersonPerListing", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        const int64_t partnerId = FeedbackTest::AddConfirmedPerson(transaction, db, "partner@example.com");
        ClaimHelper helper(db);

        FeedbackResult first = helper.Submit(transaction, ownerId, MakeClaim("venue", listings.venueId));
        ASSERT_TRUE(first.ok);
        EXPECT_EQ(helper.Submit(transaction, ownerId, MakeClaim("venue", listings.venueId)).errorCode,
                  kFeedbackErrorAlreadyClaimed);
        // Someone else may claim it too; a curator sorts it out.
        EXPECT_TRUE(helper.Submit(transaction, partnerId, MakeClaim("venue", listings.venueId)).ok);

        // Turned down, they may try again with more to go on.
        ASSERT_TRUE(TableHelpers::ListingClaims(db).Decide(transaction, first.id, "pending", "rejected", partnerId, ""));
        EXPECT_TRUE(helper.Submit(transaction, ownerId, MakeClaim("venue", listings.venueId)).ok);
    });
}

TEST(ClaimHelperTest, TheClaimantCanChangeItWhilePendingAndLetItGo) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheClaimantCanChangeItWhilePendingAndLetItGo", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        const int64_t otherId = FeedbackTest::AddConfirmedPerson(transaction, db, "other@example.com");
        ClaimHelper helper(db);
        TableHelpers::ListingClaims claims(db);
        FeedbackResult claimed = helper.Submit(transaction, ownerId, MakeClaim("organization", listings.organizationId));
        ASSERT_TRUE(claimed.ok);

        ASSERT_TRUE(helper.UpdateOwn(transaction, ownerId, claimed.id, "organizer", " Email the league. ").ok);
        EXPECT_EQ(ClaimColumn(transaction, db, claimed.id, DbSchema::kListingClaimsRelationship), "organizer");
        EXPECT_EQ(ClaimColumn(transaction, db, claimed.id, DbSchema::kListingClaimsHowToVerify), "Email the league.");
        EXPECT_EQ(helper.UpdateOwn(transaction, ownerId, claimed.id, "boss", "").errorCode, kFeedbackErrorBadValue);
        EXPECT_EQ(helper.UpdateOwn(transaction, otherId, claimed.id, "owner", "").errorCode, kFeedbackErrorNotFound);
        EXPECT_EQ(helper.DeleteOwn(transaction, otherId, claimed.id).errorCode, kFeedbackErrorNotFound);

        // Approved, it can't change, but they can let it go.
        ASSERT_TRUE(claims.Decide(transaction, claimed.id, "pending", "approved", otherId, ""));
        EXPECT_EQ(helper.UpdateOwn(transaction, ownerId, claimed.id, "owner", "").errorCode, kFeedbackErrorNotEditable);
        EXPECT_TRUE(helper.DeleteOwn(transaction, ownerId, claimed.id).ok);
        EXPECT_TRUE(claims.GetById(transaction, claimed.id).empty());

        // A declined claim stays on record.
        FeedbackResult again = helper.Submit(transaction, ownerId, MakeClaim("organization", listings.organizationId));
        ASSERT_TRUE(again.ok);
        ASSERT_TRUE(claims.Decide(transaction, again.id, "pending", "rejected", otherId, ""));
        EXPECT_EQ(helper.DeleteOwn(transaction, ownerId, again.id).errorCode, kFeedbackErrorNotEditable);
    });
}

TEST(ClaimHelperTest, ListingsYouManageNamesEachListing) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ListingsYouManageNamesEachListing", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        const int64_t otherId = FeedbackTest::AddConfirmedPerson(transaction, db, "other@example.com");
        ClaimHelper helper(db);
        FeedbackResult series = helper.Submit(transaction, ownerId, MakeClaim("series", listings.seriesId));
        ASSERT_TRUE(series.ok);
        ASSERT_TRUE(helper.Submit(transaction, otherId, MakeClaim("venue", listings.venueId)).ok);

        KeyValueTableArray own = helper.ListOwn(transaction, *Secrets::MakeSecretsHelper(db), ownerId);
        ASSERT_EQ(own.size(), 1u);
        EXPECT_EQ(own[0].at("id"), StringFromInt(series.id));
        EXPECT_EQ(own[0].at("target_type"), "series");
        EXPECT_EQ(own[0].at("target_name"), "Board Game Night");
        EXPECT_EQ(own[0].at("target_path"), "/events/series/board-game-night");
    });
}

// EV7: anyone can claim a series by its id, so claiming an 18+ one the site
// isn't showing tells them nothing about it until a curator approves them.
TEST(ClaimHelperTest, AHiddenAdultSeriesIsNamedOnlyToItsApprovedOwner) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("AHiddenAdultSeriesIsNamedOnlyToItsApprovedOwner", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        FeedbackTest::SetSiteAddress(transaction, *secrets);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        transaction.RunSqlStatement("UPDATE series SET adult = TRUE WHERE id = $1", StringFromInt(listings.seriesId));
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        const int64_t guesserId = FeedbackTest::AddConfirmedPerson(transaction, db, "guesser@example.com");
        const FeedbackWorker curator{ FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com"), kBoth };
        ClaimHelper helper(db);
        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        const int64_t owners = helper.Submit(transaction, ownerId, MakeClaim("series", listings.seriesId)).id;
        const int64_t guessers = helper.Submit(transaction, guesserId, MakeClaim("series", listings.seriesId)).id;
        EXPECT_EQ(helper.ListOwn(transaction, *secrets, ownerId).at(0).at("target_name"), "");

        ASSERT_TRUE(helper.Review(transaction, *secrets, mail, owners, "approve", "", curator).ok);
        ASSERT_TRUE(helper.Review(transaction, *secrets, mail, guessers, "reject", "", curator).ok);
        ASSERT_EQ(mail->GetMessages().size(), 2u);
        EXPECT_EQ(mail->GetMessages()[0].GetSubject(), "Your claim on Board Game Night is approved");
        EXPECT_EQ(mail->GetMessages()[1].GetSubject(), "We couldn't confirm your claim on your listing");
        EXPECT_EQ(mail->GetMessages()[1].GetBodyHtml().find("board-game-night"), std::string::npos);
        EXPECT_EQ(helper.ListOwn(transaction, *secrets, ownerId).at(0).at("target_name"), "Board Game Night");
        const KeyValueTable guessed = helper.ListOwn(transaction, *secrets, guesserId).at(0);
        EXPECT_EQ(guessed.at("target_name"), "");
        EXPECT_EQ(guessed.at("target_path"), "");
        EXPECT_EQ(guessed.at("target_withheld"), "t");

        secrets->AddSecret(transaction, Secrets::kAdultEventsListed, "true");
        const KeyValueTable listed = helper.ListOwn(transaction, *secrets, guesserId).at(0);
        EXPECT_EQ(listed.at("target_name"), "Board Game Night");
        EXPECT_FALSE(listed.contains("target_withheld"));
    });
}

TEST(ClaimHelperTest, ACuratorDecidesAndTheClaimantHears) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ACuratorDecidesAndTheClaimantHears", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        FeedbackTest::SetSiteAddress(transaction, *secrets);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com", "Olive", "Owner");
        const int64_t curatorId = FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com");
        const FeedbackWorker curator{ curatorId, kBoth };
        ClaimHelper helper(db);
        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        FeedbackResult claimed = helper.Submit(transaction, ownerId, MakeClaim("venue", listings.venueId));
        ASSERT_TRUE(claimed.ok);

        EXPECT_EQ(helper.Review(transaction, *secrets, mail, claimed.id, "bless", "", curator).errorCode,
                  kFeedbackErrorBadValue);
        // Revoking needs an approved claim.
        EXPECT_EQ(helper.Review(transaction, *secrets, mail, claimed.id, "revoke", "", curator).errorCode,
                  kFeedbackErrorNotEditable);
        EXPECT_TRUE(mail->GetMessages().empty());

        FeedbackResult approved = helper.Review(transaction, *secrets, mail, claimed.id, "approve",
                                                " Called the bar; Olive answered.\nShe's the owner. ", curator);
        ASSERT_TRUE(approved.ok) << approved.errorCode;
        EXPECT_TRUE(approved.emailed);
        EXPECT_EQ(ClaimColumn(transaction, db, claimed.id, DbSchema::kListingClaimsStatus), "approved");
        EXPECT_EQ(ClaimColumn(transaction, db, claimed.id, DbSchema::kListingClaimsReviewedByPersonId), StringFromInt(curatorId));
        EXPECT_EQ(ClaimColumn(transaction, db, claimed.id, DbSchema::kListingClaimsReviewNotes),
                  "Called the bar; Olive answered.\nShe's the owner.");
        ASSERT_EQ(mail->GetMessages().size(), 1u);
        const ::Mail::MailMessage& message = mail->GetMessages()[0];
        ASSERT_EQ(message.GetTo().size(), 1u);
        EXPECT_EQ(message.GetTo()[0].address, "owner@example.com");
        EXPECT_EQ(message.GetTo()[0].name, "Olive Owner");
        EXPECT_EQ(message.GetFrom().address, "site@example.org");
        EXPECT_EQ(message.GetSubject(), "Your claim on The Cuff is approved");
        const std::string& body = message.GetBodyHtml();
        EXPECT_NE(body.find("Hi Olive,"), std::string::npos);
        EXPECT_NE(body.find("https://example.org/guide/venues/by-id/" + StringFromInt(listings.venueId)), std::string::npos);
        EXPECT_NE(body.find("https://example.org/account/contributions"), std::string::npos);
        EXPECT_NE(body.find("Called the bar; Olive answered.<br>\r\nShe&#39;s the owner."), std::string::npos);

        // A second decision on it finds it already decided.
        EXPECT_EQ(helper.Review(transaction, *secrets, mail, claimed.id, "approve", "", curator).errorCode,
                  kFeedbackErrorNotEditable);
        FeedbackResult revoked = helper.Review(transaction, *secrets, mail, claimed.id, "revoke", "", curator);
        ASSERT_TRUE(revoked.ok);
        EXPECT_EQ(ClaimColumn(transaction, db, claimed.id, DbSchema::kListingClaimsStatus), "revoked");
        ASSERT_EQ(mail->GetMessages().size(), 2u);
        EXPECT_EQ(mail->GetMessages()[1].GetSubject(), "Your claim on The Cuff has ended");
        // No notes, no "What we checked".
        EXPECT_EQ(mail->GetMessages()[1].GetBodyHtml().find("What we checked"), std::string::npos);

        FeedbackResult second = helper.Submit(transaction, ownerId, MakeClaim("venue", listings.venueId));
        ASSERT_TRUE(second.ok);
        ASSERT_TRUE(helper.Review(transaction, *secrets, mail, second.id, "reject", "No answer.", curator).ok);
        EXPECT_EQ(ClaimColumn(transaction, db, second.id, DbSchema::kListingClaimsStatus), "rejected");
        ASSERT_EQ(mail->GetMessages().size(), 3u);
        EXPECT_EQ(mail->GetMessages()[2].GetSubject(), "We couldn't confirm your claim on The Cuff");
    });
}

// What merging two accounts can leave: a pending claim beside an approved one.
TEST(ClaimHelperTest, APendingClaimBesideAnApprovedOneCanOnlyBeRejected) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("APendingClaimBesideAnApprovedOne", [&](Transaction& transaction) {
        DbSchema::CreateListingClaimsIndexes(transaction);
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        FeedbackTest::SetSiteAddress(transaction, *secrets);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        const FeedbackWorker curator{
            FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com"), kBoth };
        const ListingTarget venue{ TableHelpers::ListingTargetType::kVenue, listings.venueId };
        const int64_t approved = FeedbackTest::AddClaim(transaction, db, ownerId, venue, "approved");
        const int64_t pending = FeedbackTest::AddClaim(transaction, db, ownerId, venue, "pending");
        ClaimHelper helper(db);
        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();

        EXPECT_EQ(helper.Review(transaction, *secrets, mail, pending, "approve", "", curator).errorCode,
                  kFeedbackErrorAlreadyClaimed);
        EXPECT_TRUE(mail->GetMessages().empty());
        EXPECT_EQ(ClaimColumn(transaction, db, pending, DbSchema::kListingClaimsStatus), "pending");

        EXPECT_TRUE(helper.Review(transaction, *secrets, mail, pending, "reject", "", curator).ok);
        EXPECT_EQ(ClaimColumn(transaction, db, approved, DbSchema::kListingClaimsStatus), "approved");
    });
}

TEST(ClaimHelperTest, ACuratorDecidesOnlyWithinTheirDomains) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("ACuratorDecidesOnlyWithinTheirDomains", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        FeedbackTest::SetSiteAddress(transaction, *secrets);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        const int64_t curatorId = FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com");
        ClaimHelper helper(db);
        ::Mail::Test::TestMailHelperPtr mail = ::Mail::Test::MakeTestMailHelper();
        const int64_t seriesClaim = helper.Submit(transaction, ownerId, MakeClaim("series", listings.seriesId)).id;
        const int64_t orgClaim = helper.Submit(transaction, ownerId, MakeClaim("organization", listings.organizationId)).id;
        const int64_t venueClaim = helper.Submit(transaction, ownerId, MakeClaim("venue", listings.venueId)).id;

        const FeedbackWorker guide{ curatorId, kGuideOnly };
        const FeedbackWorker events{ curatorId, kEventsOnly };
        EXPECT_EQ(helper.Review(transaction, *secrets, mail, seriesClaim, "approve", "", guide).errorCode, kFeedbackErrorNotFound);
        EXPECT_EQ(helper.Review(transaction, *secrets, mail, orgClaim, "approve", "", events).errorCode, kFeedbackErrorNotFound);
        EXPECT_EQ(helper.Review(transaction, *secrets, mail, 999999999, "approve", "", events).errorCode, kFeedbackErrorNotFound);
        // A venue is either's.
        EXPECT_TRUE(helper.Review(transaction, *secrets, mail, venueClaim, "approve", "", events).ok);
        EXPECT_TRUE(helper.Review(transaction, *secrets, mail, orgClaim, "approve", "", guide).ok);
        EXPECT_EQ(ClaimColumn(transaction, db, seriesClaim, DbSchema::kListingClaimsStatus), "pending");
    });
}

TEST(ClaimHelperTest, TheDecisionStandsWhenItsEmailFails) {
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("TheDecisionStandsWhenItsEmailFails", [&](Transaction& transaction) {
        DatabaseHelper db = testDb.GetDatabaseHelper();
        Secrets::SecretsHelperPtr secrets = Secrets::MakeSecretsHelper(db);
        FeedbackTest::SetSiteAddress(transaction, *secrets);
        ListingTest::Listings listings = ListingTest::AddOneOfEach(transaction, db);
        const int64_t ownerId = FeedbackTest::AddConfirmedPerson(transaction, db, "owner@example.com");
        const int64_t curatorId = FeedbackTest::AddConfirmedPerson(transaction, db, "curator@example.com");
        ClaimHelper helper(db);
        const int64_t claimId = helper.Submit(transaction, ownerId, MakeClaim("venue", listings.venueId)).id;

        FeedbackResult approved = helper.Review(transaction, *secrets, nullptr, claimId, "approve", "", { curatorId, kBoth });
        ASSERT_TRUE(approved.ok);
        EXPECT_FALSE(approved.emailed);
        EXPECT_EQ(ClaimColumn(transaction, db, claimId, DbSchema::kListingClaimsStatus), "approved");
        const std::vector<std::string> alerts = FeedbackTest::AlertDescriptions(transaction, db);
        ASSERT_EQ(alerts.size(), 1u);
        EXPECT_NE(alerts[0].find("Listing claim #" + StringFromInt(claimId)), std::string::npos);
    });
}

TEST(ClaimHelperTest, TheClaimantsEmailEscapesWhatWasTyped) {
    ClaimEmail email = RenderClaimEmail("approve", "<i>Olive</i>", "The {name} & Co", "/guide/orgs/the-co",
                                        "<script>{notes}</script>", "Community Finder", "https://example.org");
    EXPECT_EQ(email.subject, "Your claim on The {name} & Co is approved");
    EXPECT_NE(email.bodyHtml.find("Hi &lt;i&gt;Olive&lt;/i&gt;,"), std::string::npos);
    EXPECT_NE(email.bodyHtml.find("The &#123;name&#125; &amp; Co"), std::string::npos);
    EXPECT_NE(email.bodyHtml.find("&lt;script&gt;&#123;notes&#125;&lt;/script&gt;"), std::string::npos);
    EXPECT_EQ(email.bodyHtml.find("<script>"), std::string::npos);
    EXPECT_NE(email.bodyHtml.find("href=\"https://example.org/guide/orgs/the-co\""), std::string::npos);

    // No first name and no listing name still read well.
    ClaimEmail plain = RenderClaimEmail("reject", "", "", "", "", "Community Finder", "https://example.org");
    EXPECT_EQ(plain.subject, "We couldn't confirm your claim on your listing");
    EXPECT_NE(plain.bodyHtml.find("Hi there,"), std::string::npos);
}

}  // namespace
}  // namespace Feedback
