#include "business_logic/feedback/feedback_queue_helper.h"

#include "business_logic/feedback/feedback_mail.h"
#include "business_logic/feedback/feedback_text.h"
#include "business_logic/feedback/listing_target.h"
#include "business_logic/feedback/report_helper.h"
#include "db_schema/listing_claims.h"
#include "db_schema/listing_reports.h"
#include "db_schema/people.h"
#include "sql_util/database_access/transaction.h"
#include "sql_util/table_helpers/admin_alerts.h"
#include "sql_util/table_helpers/listing_claims.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "sql_util/table_helpers/people.h"
#include "util/logging.h"
#include "util/secrets/secrets_helper.h"
#include "util/types.h"

namespace Feedback {

namespace {

constexpr std::string_view kReportSubject = "About your note on {name}";
constexpr std::string_view kTipSubject = "About your tip";
constexpr std::string_view kLookedBody = R"(<p>Thanks for telling {site_name} {about}. We looked into it.</p>
<p>{outcome_line}</p>
{notes_block}<p>{site_name}</p>
)";
constexpr std::string_view kResolvedLine = "We've acted on it.";
constexpr std::string_view kDismissedLine = "We didn't change anything this time.";
constexpr std::string_view kNotesBlock = "<p><strong>What we found:</strong><br>\n{notes}</p>\n";

constexpr std::string_view kMailFailedAlert =
    "Feedback item #{report_id}: the \"we looked\" email to its sender could not be sent "
    "({error}). The decision stands.";

std::string Column(const KeyValueTable& row, std::string_view column) {
    auto it = row.find(std::string(column));
    return it == row.end() ? std::string() : it->second;
}

bool InDomains(const FeedbackDomains& reach, const FeedbackDomains& item) {
    return (reach.events && item.events) || (reach.guide && item.guide);
}

// Where "let them know" goes: the address they gave, else their account's
// confirmed one. Empty when there's neither.
::Mail::MailAddress ReplyAddress(
    Transaction& transaction, DatabaseHelper databaseHelper, const KeyValueTable& report) {
    const std::string given = Column(report, DbSchema::kListingReportsReplyEmail);
    if (!given.empty()) {
        return { "", given };
    }
    const std::string personId = Column(report, DbSchema::kListingReportsPersonId);
    if (personId.empty()) {
        return { "", "" };
    }
    const KeyValueTable person =
        TableHelpers::People(databaseHelper).GetPersonById(transaction, std::stoll(personId));
    if (person.empty() || Column(person, DbSchema::kPeopleEmailVerifiedAt).empty()) {
        return { "", "" };
    }
    return { StringTrim(Column(person, DbSchema::kPeopleFirstName) + " " +
                        Column(person, DbSchema::kPeopleLastName)),
             Column(person, DbSchema::kPeopleEmail) };
}

}  // namespace

LookedEmail RenderLookedEmail(
    bool isTip, std::string_view outcome, std::string_view listingName, std::string_view notes,
    std::string_view siteName) {
    const std::string name = listingName.empty() ? std::string("a listing") : std::string(listingName);
    const std::string notesBlock = StringTrim(std::string(notes)).empty()
        ? std::string()
        : FormatString(kNotesBlock, { { "notes", EscapeLines(notes) } });
    LookedEmail email;
    email.subject = isTip ? std::string(kTipSubject)
                          : OneLine(FormatString(kReportSubject, { { "name", name } }));
    email.bodyHtml = NormalizeCrLf(FormatString(kLookedBody, {
        { "site_name", EscapeHtml(siteName) },
        { "about", isTip ? std::string("about something we should list")
                         : "about " + EscapeHtml(name) },
        { "outcome_line", std::string(outcome == kReportOutcomeResolved ? kResolvedLine : kDismissedLine) },
        { "notes_block", notesBlock },
    }));
    return email;
}

FeedbackQueueHelper::FeedbackQueueHelper(DatabaseHelper databaseHelper)
    : databaseHelper_(databaseHelper) {}

KeyValueTableArray FeedbackQueueHelper::ListReports(
    Transaction& transaction, const FeedbackWorker& worker, std::string_view statusFilter,
    bool membersOnly, int64_t limit, int64_t offset) const {
    KeyValueTableArray rows;
    for (KeyValueTable& row : TableHelpers::ListingReports(databaseHelper_).ListForQueue(
             transaction, statusFilter, worker.domains, membersOnly, limit, offset)) {
        row[std::string(kReportCanNotifyField)] = CanNotify(transaction, row) ? "t" : "f";
        rows.push_back(WithTargetFields(transaction, databaseHelper_, std::move(row)));
    }
    return rows;
}

bool FeedbackQueueHelper::CanNotify(Transaction& transaction, const KeyValueTable& report) const {
    return !ReplyAddress(transaction, databaseHelper_, report).address.empty();
}

KeyValueTableArray FeedbackQueueHelper::ListClaims(
    Transaction& transaction, const FeedbackWorker& worker, std::string_view statusFilter) const {
    TableHelpers::People people(databaseHelper_);
    KeyValueTableArray rows;
    for (KeyValueTable& row : TableHelpers::ListingClaims(databaseHelper_).ListForQueue(
             transaction, statusFilter, worker.domains)) {
        const KeyValueTable person = people.GetPersonById(
            transaction, std::stoll(Column(row, DbSchema::kListingClaimsPersonId)));
        row["claimant_name"] = StringTrim(Column(person, DbSchema::kPeopleFirstName) + " " +
                                          Column(person, DbSchema::kPeopleLastName));
        row["claimant_email"] = Column(person, DbSchema::kPeopleEmail);
        rows.push_back(WithTargetFields(transaction, databaseHelper_, std::move(row)));
    }
    return rows;
}

FeedbackResult FeedbackQueueHelper::Resolve(
    Transaction& transaction,
    Secrets::SecretsHelper& secrets,
    const ::Mail::MailHelperPtr& mailHelper,
    int64_t reportId,
    ResolveRequest request,
    const FeedbackWorker& worker,
    int64_t nowUs) {
    request.outcome = StringTrim(request.outcome);
    request.notes = StringTrim(request.notes);
    if (request.outcome != kReportOutcomeResolved && request.outcome != kReportOutcomeDismissed) {
        return FeedbackFail(kFeedbackErrorBadValue, "outcome", "Choose resolved or dismissed.");
    }
    if (CharacterCount(request.notes) > kReviewNotesMaxLength) {
        return FeedbackFail(kFeedbackErrorTooLong, "notes", "Please keep the notes shorter.");
    }
    TableHelpers::ListingReports reports(databaseHelper_);
    const KeyValueTable report = reports.GetById(transaction, reportId);
    const std::optional<ListingTarget> target = TargetOfRow(report);
    if (report.empty() || !InDomains(worker.domains, DomainsFor(target))) {
        return FeedbackFail(kFeedbackErrorNotFound, "", "We couldn't find that item.");
    }

    // Pin-down 9: dismissing never stamps, and an event has no stamp.
    ListingTargetHelper targets(databaseHelper_);
    const bool stamp = request.stampVerified && request.outcome == kReportOutcomeResolved &&
                       target && target->type != ListingTargetType::kEvent;
    if (!reports.Decide(transaction, reportId, request.outcome, worker.personId, request.notes, stamp)) {
        return FeedbackFail(kFeedbackErrorNotEditable, "", "This one has already been decided.");
    }
    if (stamp) {
        targets.StampVerified(transaction, *target, nowUs);
    }

    FeedbackResult result = FeedbackOk(reportId);
    if (!request.notify) {
        return result;
    }
    const ::Mail::MailAddress to = ReplyAddress(transaction, databaseHelper_, report);
    if (to.address.empty()) {
        return result;
    }
    const SiteBranding site = LoadSiteBranding(transaction, secrets);
    const bool isTip = Column(report, DbSchema::kListingReportsKind) == DbSchema::kListingReportsKindTip;
    const std::string senderId = Column(report, DbSchema::kListingReportsPersonId);
    const bool named = target && MayBeNamedTo(
        transaction, databaseHelper_, secrets,
        senderId.empty() ? std::nullopt : std::optional<int64_t>(std::stoll(senderId)), *target);
    const LookedEmail email = RenderLookedEmail(
        isTip, request.outcome, named ? targets.Name(transaction, *target) : std::string(),
        request.notes, site.name);
    const std::string error =
        SendFeedbackEmail(transaction, secrets, mailHelper, to, email.subject, email.bodyHtml);
    if (error.empty()) {
        result.emailed = true;
        return result;
    }
    LogError() << "[listing_reports] event=looked_mail_failed report_id=" << reportId
               << " error=\"" << error << "\"\n";
    TableHelpers::AdminAlerts(databaseHelper_).AddAdminAlert(transaction, FormatString(
        kMailFailedAlert, { { "report_id", StringFromInt(reportId) }, { "error", error } }));
    return result;
}

FeedbackResult FeedbackQueueHelper::AddHandTip(
    Transaction& transaction, const FeedbackWorker& worker, HandTipRequest request) {
    request.source = StringTrim(request.source);
    request.message = StringTrim(request.message);
    request.replyEmail = StringTrim(request.replyEmail);
    if (!worker.domains.Any()) {
        return FeedbackFail(kFeedbackErrorNotFound, "", "Only curators can add tips.");
    }
    if (request.source != DbSchema::kListingReportsSourceNewsletter &&
        request.source != DbSchema::kListingReportsSourceEmail) {
        return FeedbackFail(kFeedbackErrorBadValue, "source", "Choose newsletter or email.");
    }
    if (request.message.empty()) {
        return FeedbackFail(kFeedbackErrorRequired, "message", "What was the tip?");
    }
    if (CharacterCount(request.message) > DbSchema::kListingReportsMessageMaxLength) {
        return FeedbackFail(kFeedbackErrorTooLong, "message", "Please keep the tip shorter.");
    }
    if (request.replyEmail.size() > kReportReplyEmailMaxLength) {
        return FeedbackFail(kFeedbackErrorTooLong, "reply_email", "That email address is too long.");
    }
    if (!request.replyEmail.empty() && !LooksLikeEmail(request.replyEmail)) {
        return FeedbackFail(kFeedbackErrorBadEmail, "reply_email",
                            "That doesn't look like an email address.");
    }
    return FeedbackOk(TableHelpers::ListingReports(databaseHelper_).Insert(transaction, {
        { std::string(DbSchema::kListingReportsKind), std::string(DbSchema::kListingReportsKindTip) },
        { std::string(DbSchema::kListingReportsSource), request.source },
        { std::string(DbSchema::kListingReportsMessage), request.message },
        { std::string(DbSchema::kListingReportsReplyEmail), request.replyEmail },
    }));
}

FeedbackSummary FeedbackQueueHelper::Summary(
    Transaction& transaction, const FeedbackWorker& worker) const {
    FeedbackSummary summary;
    summary.newReports =
        TableHelpers::ListingReports(databaseHelper_).CountNew(transaction, worker.domains);
    summary.pendingClaims =
        TableHelpers::ListingClaims(databaseHelper_).CountPending(transaction, worker.domains);
    return summary;
}

}  // namespace Feedback
