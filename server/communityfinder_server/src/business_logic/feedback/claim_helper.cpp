#include "business_logic/feedback/claim_helper.h"

#include "business_logic/feedback/feedback_mail.h"
#include "business_logic/feedback/feedback_text.h"
#include "business_logic/feedback/report_helper.h"
#include "db_schema/listing_claims.h"
#include "db_schema/people.h"
#include "sql_util/database_access/transaction.h"
#include "sql_util/table_helpers/admin_alerts.h"
#include "sql_util/table_helpers/listing_claims.h"
#include "sql_util/table_helpers/people.h"
#include "util/logging.h"
#include "util/secrets/secrets_helper.h"
#include "util/types.h"

namespace Feedback {

namespace {

constexpr std::string_view kApprovedSubject = "Your claim on {name} is approved";
constexpr std::string_view kApprovedBody = R"(<p>Hi {first_name},</p>
<p>We've approved your claim on <a href="{listing_url}">{name}</a>. From <a href="{contributions_url}">Your contributions</a> you can now send us updates about it, or tell us everything's still right, and we'll know they come from the listing's owner.</p>
{notes_block}<p>Thanks for helping keep {site_name} accurate.</p>
)";

constexpr std::string_view kRejectedSubject = "We couldn't confirm your claim on {name}";
constexpr std::string_view kRejectedBody = R"(<p>Hi {first_name},</p>
<p>We couldn't confirm that <a href="{listing_url}">{name}</a> is yours, so we haven't approved your claim.</p>
{notes_block}<p>If we got this wrong, you're welcome to claim it again from the listing's page with more about how we can check.</p>
<p>{site_name}</p>
)";

constexpr std::string_view kRevokedSubject = "Your claim on {name} has ended";
constexpr std::string_view kRevokedBody = R"(<p>Hi {first_name},</p>
<p>We've ended your claim on <a href="{listing_url}">{name}</a>. Your updates about it will no longer be marked as from the listing's owner.</p>
{notes_block}<p>{site_name}</p>
)";

constexpr std::string_view kNotesBlock =
    "<p><strong>What we checked:</strong><br>\n{notes}</p>\n";

constexpr std::string_view kMailFailedAlert =
    "Listing claim #{claim_id}: the decision email to its claimant could not be sent "
    "({error}). The decision stands; let them know another way.";

std::string Column(const KeyValueTable& row, std::string_view column) {
    auto it = row.find(std::string(column));
    return it == row.end() ? std::string() : it->second;
}

bool IsRelationship(std::string_view relationship) {
    return relationship == DbSchema::kListingClaimsRelationshipOwner ||
           relationship == DbSchema::kListingClaimsRelationshipManager ||
           relationship == DbSchema::kListingClaimsRelationshipOrganizer ||
           relationship == DbSchema::kListingClaimsRelationshipStaff ||
           relationship == DbSchema::kListingClaimsRelationshipOther;
}

FeedbackResult CheckClaimWords(std::string& relationship, std::string& howToVerify) {
    relationship = StringTrim(relationship);
    howToVerify = StringTrim(howToVerify);
    if (relationship.empty()) {
        return FeedbackFail(kFeedbackErrorRequired, "relationship", "How are you connected to it?");
    }
    if (!IsRelationship(relationship)) {
        return FeedbackFail(kFeedbackErrorBadValue, "relationship",
                            "Choose owner, manager, organizer, staff, or other.");
    }
    if (CharacterCount(howToVerify) > kClaimHowToVerifyMaxLength) {
        return FeedbackFail(kFeedbackErrorTooLong, "how_to_verify",
                            "Please keep this under " +
                                std::to_string(kClaimHowToVerifyMaxLength) + " characters.");
    }
    return FeedbackOk();
}

bool InDomains(const FeedbackDomains& reach, const FeedbackDomains& item) {
    return (reach.events && item.events) || (reach.guide && item.guide);
}

}  // namespace

ClaimEmail RenderClaimEmail(
    std::string_view decision, std::string_view firstName, std::string_view listingName,
    std::string_view listingPath, std::string_view notes, std::string_view siteName,
    std::string_view siteUrl) {
    std::string_view subject = kApprovedSubject;
    std::string_view body = kApprovedBody;
    if (decision == kClaimDecisionReject) {
        subject = kRejectedSubject;
        body = kRejectedBody;
    } else if (decision == kClaimDecisionRevoke) {
        subject = kRevokedSubject;
        body = kRevokedBody;
    }
    const std::string notesBlock = StringTrim(std::string(notes)).empty()
        ? std::string()
        : FormatString(kNotesBlock, { { "notes", EscapeLines(notes) } });
    const std::string name = listingName.empty() ? std::string("your listing") : std::string(listingName);

    ClaimEmail email;
    email.subject = OneLine(FormatString(subject, { { "name", name } }));
    email.bodyHtml = NormalizeCrLf(FormatString(body, {
        { "first_name", EscapeHtml(firstName.empty() ? std::string_view("there") : firstName) },
        { "name", EscapeHtml(name) },
        { "listing_url", EscapeHtml(std::string(siteUrl) + std::string(listingPath)) },
        { "contributions_url", EscapeHtml(std::string(siteUrl) + "/account/contributions") },
        { "notes_block", notesBlock },
        { "site_name", EscapeHtml(siteName) },
    }));
    return email;
}

ClaimHelper::ClaimHelper(DatabaseHelper databaseHelper) : databaseHelper_(databaseHelper) {}

FeedbackResult ClaimHelper::Submit(Transaction& transaction, int64_t personId, ClaimRequest request) {
    const KeyValueTable person =
        TableHelpers::People(databaseHelper_).GetPersonById(transaction, personId);
    if (person.empty()) {
        return FeedbackFail(kFeedbackErrorSignInRequired, "", "Sign in to claim a listing.");
    }
    if (Column(person, DbSchema::kPeopleEmailVerifiedAt).empty()) {
        return FeedbackFail(kFeedbackErrorEmailNotConfirmed, "",
                            "Confirm your email address first, then claim the listing.");
    }
    const std::optional<ListingTarget> target =
        ParseTarget(StringTrim(request.targetType), request.targetId);
    if (!target || !TableHelpers::IsClaimable(target->type) ||
        !ListingTargetHelper(databaseHelper_).Exists(transaction, *target)) {
        return FeedbackFail(kFeedbackErrorBadTarget, "target_type",
                            "You can claim a venue, an organization, a service, or a series.");
    }
    FeedbackResult words = CheckClaimWords(request.relationship, request.howToVerify);
    if (!words.ok) {
        return words;
    }
    // The partial unique index refuses only a second pending claim; one beside
    // an approved claim is refused here alone.
    for (const KeyValueTable& claim :
         TableHelpers::ListingClaims(databaseHelper_).ListForPerson(transaction, personId)) {
        const std::optional<ListingTarget> claimed = TargetOfRow(claim);
        const std::string status = Column(claim, DbSchema::kListingClaimsStatus);
        if (claimed && claimed->type == target->type && claimed->id == target->id &&
            (status == DbSchema::kListingClaimsStatusPending ||
             status == DbSchema::kListingClaimsStatusApproved)) {
            return FeedbackFail(kFeedbackErrorAlreadyClaimed, "",
                                "You've already claimed this one.");
        }
    }
    return FeedbackOk(TableHelpers::ListingClaims(databaseHelper_).Insert(transaction, {
        { std::string(DbSchema::kListingClaimsPersonId), StringFromInt(personId) },
        { std::string(ColumnFor(target->type)), StringFromInt(target->id) },
        { std::string(DbSchema::kListingClaimsRelationship), request.relationship },
        { std::string(DbSchema::kListingClaimsHowToVerify), request.howToVerify },
    }));
}

FeedbackResult ClaimHelper::UpdateOwn(
    Transaction& transaction, int64_t personId, int64_t claimId, std::string relationship,
    std::string howToVerify) {
    TableHelpers::ListingClaims claims(databaseHelper_);
    const KeyValueTable row = claims.GetById(transaction, claimId);
    if (row.empty() || Column(row, DbSchema::kListingClaimsPersonId) != StringFromInt(personId)) {
        return FeedbackFail(kFeedbackErrorNotFound, "", "We couldn't find that claim.");
    }
    FeedbackResult words = CheckClaimWords(relationship, howToVerify);
    if (!words.ok) {
        return words;
    }
    if (!claims.UpdatePending(transaction, claimId, personId, relationship, howToVerify)) {
        return FeedbackFail(kFeedbackErrorNotEditable, "",
                            "We've already decided this claim, so it can't be changed.");
    }
    return FeedbackOk(claimId);
}

FeedbackResult ClaimHelper::DeleteOwn(Transaction& transaction, int64_t personId, int64_t claimId) {
    TableHelpers::ListingClaims claims(databaseHelper_);
    const KeyValueTable row = claims.GetById(transaction, claimId);
    if (row.empty() || Column(row, DbSchema::kListingClaimsPersonId) != StringFromInt(personId)) {
        return FeedbackFail(kFeedbackErrorNotFound, "", "We couldn't find that claim.");
    }
    if (!claims.DeleteOwn(transaction, claimId, personId)) {
        return FeedbackFail(kFeedbackErrorNotEditable, "",
                            "A declined or ended claim stays on record.");
    }
    return FeedbackOk(claimId);
}

KeyValueTableArray ClaimHelper::ListOwn(
    Transaction& transaction, Secrets::SecretsHelper& secrets, int64_t personId) const {
    KeyValueTableArray rows;
    for (KeyValueTable& row :
         TableHelpers::ListingClaims(databaseHelper_).ListForPerson(transaction, personId)) {
        rows.push_back(
            WithTargetFieldsFor(transaction, databaseHelper_, secrets, personId, std::move(row)));
    }
    return rows;
}

FeedbackResult ClaimHelper::Review(
    Transaction& transaction,
    Secrets::SecretsHelper& secrets,
    const ::Mail::MailHelperPtr& mailHelper,
    int64_t claimId,
    std::string_view decision,
    std::string notes,
    const FeedbackWorker& reviewer) {
    std::string_view fromStatus;
    std::string_view toStatus;
    if (decision == kClaimDecisionApprove) {
        fromStatus = DbSchema::kListingClaimsStatusPending;
        toStatus = DbSchema::kListingClaimsStatusApproved;
    } else if (decision == kClaimDecisionReject) {
        fromStatus = DbSchema::kListingClaimsStatusPending;
        toStatus = DbSchema::kListingClaimsStatusRejected;
    } else if (decision == kClaimDecisionRevoke) {
        fromStatus = DbSchema::kListingClaimsStatusApproved;
        toStatus = DbSchema::kListingClaimsStatusRevoked;
    } else {
        return FeedbackFail(kFeedbackErrorBadValue, "decision",
                            "Choose approve, reject, or revoke.");
    }
    notes = StringTrim(notes);
    if (CharacterCount(notes) > 5000) {
        return FeedbackFail(kFeedbackErrorTooLong, "notes", "Please keep the notes shorter.");
    }

    TableHelpers::ListingClaims claims(databaseHelper_);
    const KeyValueTable row = claims.GetById(transaction, claimId);
    const std::optional<ListingTarget> target = TargetOfRow(row);
    if (row.empty() || !target || !InDomains(reviewer.domains, DomainsFor(target))) {
        return FeedbackFail(kFeedbackErrorNotFound, "", "We couldn't find that claim.");
    }
    // Two accounts merged into one can leave a pending claim beside an approved
    // one, and only one may be approved.
    if (decision == kClaimDecisionApprove &&
        Column(row, DbSchema::kListingClaimsStatus) == fromStatus &&
        claims.HasApprovedClaim(
            transaction, std::stoll(Column(row, DbSchema::kListingClaimsPersonId)), *target)) {
        return FeedbackFail(kFeedbackErrorAlreadyClaimed, "",
                            "They already have an approved claim on this listing, so this one "
                            "isn't needed. You can reject it.");
    }
    if (!claims.Decide(transaction, claimId, fromStatus, toStatus, reviewer.personId, notes)) {
        return FeedbackFail(kFeedbackErrorNotEditable, "",
                            "This claim has already been decided.");
    }

    FeedbackResult result = FeedbackOk(claimId);
    const int64_t claimantId = std::stoll(Column(row, DbSchema::kListingClaimsPersonId));
    const KeyValueTable person = TableHelpers::People(databaseHelper_).GetPersonById(transaction, claimantId);
    ListingTargetHelper targets(databaseHelper_);
    const SiteBranding site = LoadSiteBranding(transaction, secrets);
    // The decision is already saved, so an approved claimant reads its name.
    const bool named = MayBeNamedTo(transaction, databaseHelper_, secrets, claimantId, *target);
    const ClaimEmail email = RenderClaimEmail(
        decision, Column(person, DbSchema::kPeopleFirstName),
        named ? targets.Name(transaction, *target) : std::string(),
        named ? targets.PublicPath(transaction, *target) : std::string(), notes, site.name, site.url);
    const std::string name = StringTrim(Column(person, DbSchema::kPeopleFirstName) + " " +
                                        Column(person, DbSchema::kPeopleLastName));
    const std::string error = SendFeedbackEmail(
        transaction, secrets, mailHelper, { name, Column(person, DbSchema::kPeopleEmail) },
        email.subject, email.bodyHtml);
    if (error.empty()) {
        result.emailed = true;
        return result;
    }
    LogError() << "[listing_claims] event=decision_mail_failed claim_id=" << claimId
               << " error=\"" << error << "\"\n";
    TableHelpers::AdminAlerts(databaseHelper_).AddAdminAlert(transaction, FormatString(
        kMailFailedAlert, { { "claim_id", StringFromInt(claimId) }, { "error", error } }));
    return result;
}

}  // namespace Feedback
