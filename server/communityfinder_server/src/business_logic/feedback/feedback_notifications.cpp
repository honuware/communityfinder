#include "business_logic/feedback/feedback_notifications.h"

#include <algorithm>
#include <map>

#include "business_logic/feedback/feedback_mail.h"
#include "business_logic/feedback/feedback_settings.h"
#include "business_logic/feedback/feedback_text.h"
#include "db_schema/events.h"
#include "db_schema/feedback_email_paces.h"
#include "db_schema/guide_pages.h"
#include "db_schema/listing_claims.h"
#include "db_schema/listing_reports.h"
#include "sql_util/database_access/transaction.h"
#include "sql_util/table_helpers/admin_alerts.h"
#include "sql_util/table_helpers/feedback_email_paces.h"
#include "sql_util/table_helpers/listing_claims.h"
#include "sql_util/table_helpers/listing_reports.h"
#include "util/logging.h"
#include "util/secrets/secrets_helper.h"
#include "util/types.h"

namespace Feedback {

namespace {

constexpr std::string_view kClaimKind = "claim";

constexpr std::string_view kOneSubject = "New on Feedback: {what}";
constexpr std::string_view kListSubject = "{count} new on Feedback";
constexpr std::string_view kBody = R"(<p>{intro}</p>
<ul>
{items}</ul>
<p><a href="{feedback_url}">Open Feedback</a> to look at {them}.</p>
<p>You get these emails {pace_words}. You can change that at the top of the Feedback page.</p>
)";
constexpr std::string_view kItem = "<li>{what}</li>\n";

constexpr std::string_view kMailFailedAlert =
    "The feedback queue email to {email} could not be sent ({error}). The items are still on "
    "the Feedback page.";

// Each worker's holdings, one row per person: the two booleans say which of
// the permissions any of their roles grants.
constexpr std::string_view kSqlWorkers =
    "SELECT p.id, p.email, p.first_name, p.last_name, "
    "bool_or(perm.name = $1) AS events, bool_or(perm.name = $2) AS guide "
    "FROM people p "
    "JOIN role_assignments ra ON ra.person_id = p.id "
    "JOIN role_permissions rp ON rp.role_id = ra.role_id "
    "JOIN permissions perm ON perm.id = rp.permission_id "
    "WHERE perm.name IN ($1, $2) AND p.email_verified_at IS NOT NULL "
    "GROUP BY p.id, p.email, p.first_name, p.last_name ORDER BY p.id";

std::string Column(const KeyValueTable& row, std::string_view column) {
    auto it = row.find(std::string(column));
    return it == row.end() ? std::string() : it->second;
}

std::string KindWords(std::string_view kind) {
    if (kind == DbSchema::kListingReportsKindClosed) return "Reported closed";
    if (kind == DbSchema::kListingReportsKindMoved) return "Reported moved";
    if (kind == DbSchema::kListingReportsKindOutOfDate) return "Something out of date";
    if (kind == DbSchema::kListingReportsKindNewInfo) return "Something new";
    if (kind == DbSchema::kListingReportsKindTip) return "A tip";
    if (kind == DbSchema::kListingReportsKindOwnerUpdate) return "An owner's update";
    if (kind == DbSchema::kListingReportsKindOwnerConfirmed) return "An owner says it's all still right";
    if (kind == kClaimKind) return "A claim";
    return "Something new";
}

// "A tip", "Reported closed: The Cuff".
std::string Describe(const NewItem& item) {
    if (item.listingName.empty()) {
        return KindWords(item.kind);
    }
    return KindWords(item.kind) + ": " + item.listingName;
}

bool IsPace(std::string_view pace) {
    return pace == DbSchema::kFeedbackEmailPacesPaceEveryItem ||
           pace == DbSchema::kFeedbackEmailPacesPaceHourly ||
           pace == DbSchema::kFeedbackEmailPacesPaceDaily ||
           pace == DbSchema::kFeedbackEmailPacesPaceNone;
}

// The pace they chose, by name. Found in the 12/5 live walkthrough: going by
// the item count told an hourly worker with one new item "for each new item".
std::string PaceWords(std::string_view pace) {
    if (pace == DbSchema::kFeedbackEmailPacesPaceDaily) return "at most once a day";
    if (pace == DbSchema::kFeedbackEmailPacesPaceHourly) return "at most once an hour";
    return "for each new item";
}

}  // namespace

WorkerEmail RenderWorkerEmail(const std::vector<NewItem>& items, std::string_view pace,
                              std::string_view siteName, std::string_view siteUrl) {
    std::string list;
    for (const NewItem& item : items) {
        list += FormatString(kItem, { { "what", EscapeHtml(Describe(item)) } });
    }
    WorkerEmail email;
    if (items.size() == 1) {
        email.subject = OneLine(FormatString(kOneSubject, { { "what", Describe(items.front()) } }));
    } else {
        email.subject = FormatString(kListSubject, { { "count", StringFromInt(static_cast<int64_t>(items.size())) } });
    }
    const std::string intro = items.size() == 1
        ? "There's something new on " + EscapeHtml(siteName) + "'s Feedback page:"
        : "There are " + StringFromInt(static_cast<int64_t>(items.size())) + " new items on " +
              EscapeHtml(siteName) + "'s Feedback page:";
    email.bodyHtml = NormalizeCrLf(FormatString(kBody, {
        { "intro", intro },
        { "items", list },
        { "feedback_url", EscapeHtml(std::string(siteUrl) + "/admin/feedback") },
        { "them", items.size() == 1 ? "it" : "them" },
        { "pace_words", PaceWords(pace) },
    }));
    return email;
}

FeedbackNotifications::FeedbackNotifications(DatabaseHelper databaseHelper)
    : databaseHelper_(databaseHelper) {}

std::vector<QueueWorker> FeedbackNotifications::Workers(Transaction& transaction) const {
    std::vector<QueueWorker> workers;
    for (const KeyValueTable& row : transaction.RunSqlStatementReturningKeyValueTableArray(
             kSqlWorkers, std::string(DbSchema::kPermissionManageEvents),
             std::string(DbSchema::kPermissionManageGuide))) {
        QueueWorker worker;
        worker.personId = std::stoll(Column(row, "id"));
        worker.email = Column(row, "email");
        worker.name = StringTrim(Column(row, "first_name") + " " + Column(row, "last_name"));
        worker.domains.events = Column(row, "events") == "t";
        worker.domains.guide = Column(row, "guide") == "t";
        workers.push_back(std::move(worker));
    }
    return workers;
}

std::string FeedbackNotifications::GetEmailPace(Transaction& transaction, int64_t personId) const {
    const KeyValueTable row =
        TableHelpers::FeedbackEmailPaces(databaseHelper_).GetForPerson(transaction, personId);
    const std::string pace = Column(row, DbSchema::kFeedbackEmailPacesPace);
    return pace.empty() ? std::string(DbSchema::kFeedbackEmailPacesPaceHourly) : pace;
}

FeedbackResult FeedbackNotifications::SetEmailPace(
    Transaction& transaction, int64_t personId, std::string_view pace, int64_t nowUs) {
    if (!IsPace(pace)) {
        return FeedbackFail(kFeedbackErrorBadValue, "pace",
                            "Choose every_item, hourly, daily, or none.");
    }
    TableHelpers::FeedbackEmailPaces(databaseHelper_).SetPace(transaction, personId, pace, nowUs);
    return FeedbackOk(personId);
}

NotificationCounts FeedbackNotifications::RunFeedbackNotifications(
    Transaction& transaction,
    Secrets::SecretsHelper& secrets,
    const ::Mail::MailHelperPtr& mailHelper,
    int64_t nowUs) {
    NotificationCounts counts;
    TableHelpers::FeedbackEmailPaces paces(databaseHelper_);
    TableHelpers::ListingReports reports(databaseHelper_);
    TableHelpers::ListingClaims claims(databaseHelper_);
    ListingTargetHelper targets(databaseHelper_);
    std::map<std::pair<int, int64_t>, std::string> names;  // (type, id) -> name, per run
    auto nameOf = [&](const KeyValueTable& row) {
        const std::optional<ListingTarget> target = TargetOfRow(row);
        if (!target) return std::string();
        const auto key = std::make_pair(static_cast<int>(target->type), target->id);
        auto it = names.find(key);
        if (it == names.end()) {
            it = names.emplace(key, targets.Name(transaction, *target)).first;
        }
        return it->second;
    };
    SiteBranding site;
    bool siteLoaded = false;

    for (const QueueWorker& worker : Workers(transaction)) {
        ++counts.workers;
        const KeyValueTable pace = paces.StartFrom(transaction, worker.personId, nowUs);
        const int64_t toldThrough = std::stoll(Column(pace, DbSchema::kFeedbackEmailPacesToldThroughUs));
        const int64_t lastSent = std::stoll(Column(pace, DbSchema::kFeedbackEmailPacesLastSentUs));
        const std::string paceName = Column(pace, DbSchema::kFeedbackEmailPacesPace);

        std::vector<NewItem> items;
        for (const KeyValueTable& row :
             reports.ListNewSince(transaction, toldThrough, nowUs, worker.domains)) {
            items.push_back({ Column(row, DbSchema::kListingReportsKind), nameOf(row),
                              std::stoll(Column(row, DbSchema::kListingReportsCreatedUs)) });
        }
        for (const KeyValueTable& row :
             claims.ListPendingSince(transaction, toldThrough, nowUs, worker.domains)) {
            items.push_back({ std::string(kClaimKind), nameOf(row),
                              std::stoll(Column(row, DbSchema::kListingClaimsCreatedUs)) });
        }
        if (items.empty()) {
            continue;
        }
        std::stable_sort(items.begin(), items.end(),
                         [](const NewItem& a, const NewItem& b) { return a.createdUs < b.createdUs; });
        // The stamp moves to the newest item told, not to now, so an item
        // committed a moment late is still found next time.
        const int64_t newest = items.back().createdUs;

        if (paceName == DbSchema::kFeedbackEmailPacesPaceNone) {
            paces.MoveToldThrough(transaction, worker.personId, newest);
            counts.itemsTold += static_cast<int64_t>(items.size());
            continue;
        }
        const int64_t period = paceName == DbSchema::kFeedbackEmailPacesPaceDaily ? kDayUs
                             : paceName == DbSchema::kFeedbackEmailPacesPaceHourly ? kHourUs
                             : 0;
        if (period > 0 && lastSent > 0 && nowUs - lastSent < period) {
            continue;  // they wait for the period to pass
        }

        if (!siteLoaded) {
            site = LoadSiteBranding(transaction, secrets);
            siteLoaded = true;
        }
        std::vector<std::vector<NewItem>> emails;
        if (period == 0) {
            for (const NewItem& item : items) emails.push_back({ item });
        } else {
            emails.push_back(items);
        }
        for (const std::vector<NewItem>& emailItems : emails) {
            const WorkerEmail email = RenderWorkerEmail(emailItems, paceName, site.name, site.url);
            const std::string error = SendFeedbackEmail(
                transaction, secrets, mailHelper, { worker.name, worker.email }, email.subject,
                email.bodyHtml);
            if (error.empty()) {
                ++counts.emailsSent;
                continue;
            }
            ++counts.emailsFailed;
            LogError() << "[feedback_queue] event=worker_mail_failed person_id=" << worker.personId
                       << " error=\"" << error << "\"\n";
            TableHelpers::AdminAlerts(databaseHelper_).AddAdminAlert(transaction, FormatString(
                kMailFailedAlert, { { "email", worker.email }, { "error", error } }));
            break;  // one alert per worker per run is enough
        }
        paces.RecordSent(transaction, worker.personId, newest, nowUs);
        counts.itemsTold += static_cast<int64_t>(items.size());
    }
    return counts;
}

PurgeCounts FeedbackNotifications::PurgeOldFeedback(
    Transaction& transaction, Secrets::SecretsHelper& secrets, int64_t nowUs) {
    PurgeCounts counts;
    counts.keepDays = LoadFeedbackSettings(secrets, transaction).keepDays;
    counts.deleted = TableHelpers::ListingReports(databaseHelper_)
                         .DeleteDecidedBefore(transaction, nowUs - counts.keepDays * kDayUs);
    return counts;
}

}  // namespace Feedback
