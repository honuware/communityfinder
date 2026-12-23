#include "business_logic/feedback/report_helper.h"

#include "business_logic/events/event_visibility.h"
#include "business_logic/feedback/feedback_settings.h"
#include "business_logic/feedback/feedback_text.h"
#include "db_schema/events.h"
#include "db_schema/listing_reports.h"
#include "db_schema/people.h"
#include "db_schema/series.h"
#include "sql_util/database_access/transaction.h"
#include "sql_util/table_helpers/listing_claims.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "sql_util/table_helpers/people.h"
#include "util/secrets/secrets_helper.h"
#include "util/types.h"

namespace Feedback {

namespace {

std::string Column(const KeyValueTable& row, std::string_view column) {
    auto it = row.find(std::string(column));
    return it == row.end() ? std::string() : it->second;
}

FeedbackResult Fail(std::string_view code, std::string_view field, std::string_view message) {
    return FeedbackFail(code, field, message);
}

FeedbackResult Ok() {
    return FeedbackOk();
}

// The groups a kind belongs to. A sender's edit may move within one.
enum class KindGroup { kReport, kTip, kOwner, kNone };

KindGroup GroupOf(std::string_view kind) {
    if (kind == DbSchema::kListingReportsKindClosed || kind == DbSchema::kListingReportsKindMoved ||
        kind == DbSchema::kListingReportsKindOutOfDate || kind == DbSchema::kListingReportsKindNewInfo) {
        return KindGroup::kReport;
    }
    if (kind == DbSchema::kListingReportsKindTip) {
        return KindGroup::kTip;
    }
    if (kind == DbSchema::kListingReportsKindOwnerUpdate ||
        kind == DbSchema::kListingReportsKindOwnerConfirmed) {
        return KindGroup::kOwner;
    }
    // photo_removal comes only from CM3's form, never through these.
    return KindGroup::kNone;
}

bool TakesADate(std::string_view kind) {
    return kind == DbSchema::kListingReportsKindClosed || kind == DbSchema::kListingReportsKindMoved;
}

// The message, the date and the reply address: what both a new report and a
// sender's edit carry. Trims in place.
FeedbackResult CheckWords(std::string_view kind, std::string& message,
                          const std::optional<int64_t>& effectiveDateUs, std::string& replyEmail,
                          int64_t messageMaxLength) {
    message = StringTrim(message);
    replyEmail = StringTrim(replyEmail);
    // "Everything's still right" says all it needs to.
    if (message.empty() && kind != DbSchema::kListingReportsKindOwnerConfirmed) {
        return Fail(kFeedbackErrorRequired, "message", "Tell us what you noticed.");
    }
    if (static_cast<int64_t>(CharacterCount(message)) > messageMaxLength) {
        return Fail(kFeedbackErrorTooLong, "message",
                    "Please keep your message under " + std::to_string(messageMaxLength) +
                        " characters.");
    }
    if (effectiveDateUs && (!TakesADate(kind) || *effectiveDateUs <= 0)) {
        return Fail(kFeedbackErrorBadDate, "effective_date_us",
                    "A date only goes with \"It's closed\" or \"It moved\".");
    }
    if (replyEmail.size() > kReportReplyEmailMaxLength) {
        return Fail(kFeedbackErrorTooLong, "reply_email", "That email address is too long.");
    }
    if (!replyEmail.empty() && !LooksLikeEmail(replyEmail)) {
        return Fail(kFeedbackErrorBadEmail, "reply_email", "That doesn't look like an email address.");
    }
    return Ok();
}

bool HasConfirmedEmail(Transaction& transaction, DatabaseHelper databaseHelper, int64_t personId) {
    const KeyValueTable person =
        TableHelpers::People(databaseHelper).GetPersonById(transaction, personId);
    return !person.empty() && !Column(person, DbSchema::kPeopleEmailVerifiedAt).empty();
}

}  // namespace

ReportHelper::ReportHelper(DatabaseHelper databaseHelper) : databaseHelper_(databaseHelper) {}

bool ReportHelper::IsOwner(
    Transaction& transaction, int64_t personId, const ListingTarget& target) const {
    TableHelpers::ListingClaims claims(databaseHelper_);
    if (claims.HasApprovedClaim(transaction, personId, target)) {
        return true;
    }
    const std::optional<ListingTarget> series =
        ListingTargetHelper(databaseHelper_).SeriesOf(transaction, target);
    return series && claims.HasApprovedClaim(transaction, personId, *series);
}

FeedbackResult ReportHelper::Submit(
    Transaction& transaction,
    Secrets::SecretsHelper& secrets,
    ReportRequest request,
    const ReportSender& sender,
    ReportLimiters limiters,
    int64_t nowUs) {
    if (!StringTrim(request.website).empty()) {
        FeedbackResult dropped = Ok();
        dropped.dropped = true;
        return dropped;
    }
    const FeedbackSettings settings = LoadFeedbackSettings(secrets, transaction);
    const bool signedIn = sender.personId.has_value();
    if (!signedIn && !settings.acceptSignedOut) {
        return Fail(kFeedbackErrorSignInRequired, "", "Sign in to tell us.");
    }

    // The checks.
    request.kind = StringTrim(request.kind);
    request.targetType = StringTrim(request.targetType);
    request.pagePath = StringTrim(request.pagePath);
    request.pageTitle = StringTrim(request.pageTitle);
    const KindGroup group = GroupOf(request.kind);
    if (group == KindGroup::kNone) {
        return Fail(request.kind.empty() ? kFeedbackErrorRequired : kFeedbackErrorBadKind, "kind",
                    "Tell us what kind of change it is.");
    }
    std::optional<ListingTarget> target;
    ListingTargetHelper targets(databaseHelper_);
    if (group == KindGroup::kTip) {
        if (!request.targetType.empty() || request.targetId != 0) {
            return Fail(kFeedbackErrorBadTarget, "target_type",
                        "A tip is about something we don't list yet.");
        }
    } else {
        target = ParseTarget(request.targetType, request.targetId);
        if (!target || !targets.Exists(transaction, *target)) {
            return Fail(kFeedbackErrorBadTarget, "target_type",
                        "We couldn't find what this is about. It may have been removed.");
        }
    }
    if (request.pagePath.empty()) {
        return Fail(kFeedbackErrorRequired, "page_path", "Which page are you on?");
    }
    if (request.pagePath.size() > kReportPagePathMaxLength) {
        return Fail(kFeedbackErrorTooLong, "page_path", "The page address is too long.");
    }
    if (!IsSitePath(request.pagePath)) {
        return Fail(kFeedbackErrorBadPage, "page_path", "The page must be one of this site's.");
    }
    if (request.pageTitle.empty()) {
        return Fail(kFeedbackErrorRequired, "page_title", "Which page are you on?");
    }
    if (CharacterCount(request.pageTitle) > kReportPageTitleMaxLength) {
        return Fail(kFeedbackErrorTooLong, "page_title", "The page title is too long.");
    }
    FeedbackResult words = CheckWords(request.kind, request.message, request.effectiveDateUs,
                                      request.replyEmail, settings.messageMaxLength);
    if (!words.ok) {
        return words;
    }

    // An owner's kinds need a confirmed account holding an approved claim.
    const bool isOwner = signedIn && target && IsOwner(transaction, *sender.personId, *target);
    if (group == KindGroup::kOwner) {
        if (!signedIn) {
            return Fail(kFeedbackErrorSignInRequired, "",
                        "Sign in to update a listing you manage.");
        }
        if (!HasConfirmedEmail(transaction, databaseHelper_, *sender.personId)) {
            return Fail(kFeedbackErrorEmailNotConfirmed, "",
                        "Confirm your email address first, then send your update.");
        }
        if (!isOwner) {
            return Fail(kFeedbackErrorNotOwner, "",
                        "Only someone whose claim on this listing we've approved can send that.");
        }
    }

    // Counted only once it passes, so a refused form costs the sender nothing.
    const bool allowed = signedIn
        ? limiters.member.TryAcquire("person:" + StringFromInt(*sender.personId), nowUs,
                                     settings.memberHourly, VisitorRateLimiter::kNoSiteWideCap)
        : limiters.signedOut.TryAcquire(sender.visitor, nowUs, settings.signedOutVisitorHourly,
                                        settings.signedOutSiteHourly);
    if (!allowed) {
        return Fail(kFeedbackErrorRateLimited, "",
                    "You've sent several in the last hour. Please try again later, or email us.");
    }

    KeyValueTable values = {
        { std::string(DbSchema::kListingReportsKind), request.kind },
        { std::string(DbSchema::kListingReportsPagePath), request.pagePath },
        { std::string(DbSchema::kListingReportsPageTitle), request.pageTitle },
        { std::string(DbSchema::kListingReportsMessage), request.message },
        { std::string(DbSchema::kListingReportsReplyEmail), request.replyEmail },
        { std::string(DbSchema::kListingReportsFromMember), signedIn ? "true" : "false" },
        { std::string(DbSchema::kListingReportsFromOwner), isOwner ? "true" : "false" },
        { std::string(DbSchema::kListingReportsSource),
          std::string(DbSchema::kListingReportsSourceSite) },
    };
    if (target) {
        values[std::string(ColumnFor(target->type))] = StringFromInt(target->id);
    }
    if (request.effectiveDateUs) {
        values[std::string(DbSchema::kListingReportsEffectiveDateUs)] =
            StringFromInt(*request.effectiveDateUs);
    }
    // Pin-down 11: nothing about a health listing is tied to an account.
    const bool keptWithAccount = signedIn && !(target && targets.IsHealth(transaction, *target));
    if (keptWithAccount) {
        values[std::string(DbSchema::kListingReportsPersonId)] = StringFromInt(*sender.personId);
    }
    FeedbackResult result = Ok();
    result.id = TableHelpers::ListingReports(databaseHelper_).Insert(transaction, values);
    result.keptWithAccount = keptWithAccount;
    return result;
}

FeedbackResult ReportHelper::UpdateOwn(
    Transaction& transaction,
    Secrets::SecretsHelper& secrets,
    int64_t personId,
    int64_t reportId,
    ReportEditRequest edit) {
    TableHelpers::ListingReports reports(databaseHelper_);
    const KeyValueTable row = reports.GetById(transaction, reportId);
    if (row.empty() || Column(row, DbSchema::kListingReportsPersonId) != StringFromInt(personId)) {
        return Fail(kFeedbackErrorNotFound, "", "We couldn't find that report.");
    }
    if (Column(row, DbSchema::kListingReportsStatus) != DbSchema::kListingReportsStatusNew) {
        return Fail(kFeedbackErrorNotEditable, "",
                    "We've already looked at this one, so it can't be changed.");
    }
    const std::string currentKind = Column(row, DbSchema::kListingReportsKind);
    edit.kind = StringTrim(edit.kind);
    if (edit.kind.empty()) {
        edit.kind = currentKind;
    }
    const KindGroup group = GroupOf(edit.kind);
    if (group == KindGroup::kNone || group != GroupOf(currentKind)) {
        return Fail(kFeedbackErrorBadKind, "kind", "That kind can't be changed to this one.");
    }
    const FeedbackSettings settings = LoadFeedbackSettings(secrets, transaction);
    FeedbackResult words = CheckWords(edit.kind, edit.message, edit.effectiveDateUs,
                                      edit.replyEmail, settings.messageMaxLength);
    if (!words.ok) {
        return words;
    }
    if (group == KindGroup::kOwner) {
        const std::optional<ListingTarget> target = TargetOfRow(row);
        if (!target || !IsOwner(transaction, personId, *target)) {
            return Fail(kFeedbackErrorNotOwner, "",
                        "Only someone whose claim on this listing we've approved can send that.");
        }
    }

    TableHelpers::ListingReportEdit update;
    update.kind = edit.kind;
    update.message = edit.message;
    update.effectiveDateUs = edit.effectiveDateUs;
    update.replyEmail = edit.replyEmail;
    // Decided between the read and the write.
    if (!reports.UpdateOwn(transaction, reportId, personId, update)) {
        return Fail(kFeedbackErrorNotEditable, "",
                    "We've already looked at this one, so it can't be changed.");
    }
    FeedbackResult result = Ok();
    result.id = reportId;
    return result;
}

FeedbackResult ReportHelper::DeleteOwn(Transaction& transaction, int64_t personId, int64_t reportId) {
    TableHelpers::ListingReports reports(databaseHelper_);
    const KeyValueTable row = reports.GetById(transaction, reportId);
    if (row.empty() || Column(row, DbSchema::kListingReportsPersonId) != StringFromInt(personId)) {
        return Fail(kFeedbackErrorNotFound, "", "We couldn't find that report.");
    }
    if (!reports.DeleteOwn(transaction, reportId, personId)) {
        return Fail(kFeedbackErrorNotEditable, "",
                    "We've already looked at this one, so it can't be withdrawn.");
    }
    FeedbackResult result = Ok();
    result.id = reportId;
    return result;
}

KeyValueTableArray ReportHelper::ListOwn(
    Transaction& transaction, Secrets::SecretsHelper& secrets, int64_t personId) const {
    KeyValueTableArray rows;
    for (KeyValueTable& row :
         TableHelpers::ListingReports(databaseHelper_).ListForPerson(transaction, personId)) {
        rows.push_back(
            WithTargetFieldsFor(transaction, databaseHelper_, secrets, personId, std::move(row)));
    }
    return rows;
}

KeyValueTable WithTargetFields(
    Transaction& transaction, DatabaseHelper databaseHelper, KeyValueTable row) {
    const std::optional<ListingTarget> target = TargetOfRow(row);
    if (!target) {
        row["target_type"] = "";
        row["target_id"] = "";
        row["target_name"] = "";
        row["target_path"] = "";
        return row;
    }
    ListingTargetHelper targets(databaseHelper);
    row["target_type"] = std::string(TargetTypeName(target->type));
    row["target_id"] = StringFromInt(target->id);
    row["target_name"] = targets.Name(transaction, *target);
    row["target_path"] = targets.PublicPath(transaction, *target);
    return row;
}

bool MayBeNamedTo(
    Transaction& transaction, DatabaseHelper databaseHelper, Secrets::SecretsHelper& secrets,
    std::optional<int64_t> personId, const ListingTarget& target) {
    std::string_view table;
    if (target.type == ListingTargetType::kEvent) {
        table = DbSchema::kEventsTable;
    } else if (target.type == ListingTargetType::kSeries) {
        table = DbSchema::kSeriesTable;
    } else {
        return true;
    }
    return !Events::IsHiddenAdultListing(databaseHelper, secrets, transaction, table, target.id) ||
           (personId && ReportHelper(databaseHelper).IsOwner(transaction, *personId, target));
}

KeyValueTable WithTargetFieldsFor(
    Transaction& transaction, DatabaseHelper databaseHelper, Secrets::SecretsHelper& secrets,
    int64_t personId, KeyValueTable row) {
    const std::optional<ListingTarget> target = TargetOfRow(row);
    row = WithTargetFields(transaction, databaseHelper, std::move(row));
    if (target && !MayBeNamedTo(transaction, databaseHelper, secrets, personId, *target)) {
        row["target_name"] = "";
        row["target_path"] = "";
        row["target_withheld"] = "t";
    }
    return row;
}

}  // namespace Feedback
