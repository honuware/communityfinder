#include "commands/feedback_commands.h"

#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "business_logic/feedback/claim_helper.h"
#include "business_logic/feedback/feedback_notifications.h"
#include "business_logic/feedback/feedback_queue_helper.h"
#include "business_logic/feedback/feedback_result.h"
#include "business_logic/feedback/listing_target.h"
#include "business_logic/feedback/report_helper.h"
#include "business_logic/feedback/visitor_rate_limiter.h"
#include "db_schema/listing_claims.h"
#include "db_schema/listing_reports.h"
#include "sql_util/table_helpers/people.h"
#include "util/types.h"

#include "command_runner.h"
#include "console_colors.h"

namespace TestHelper {

namespace {

// Signed-out sends are counted under this, in limiters made fresh for each
// command, so the helper never uses up the site's own.
constexpr std::string_view kVisitor = "test-helper";
constexpr int64_t kFreshLimit = 1000;
constexpr std::string_view kDefaultMessage = "Sent from the test helper.";
constexpr std::string_view kTipsPath = "/tips";
constexpr std::string_view kTipsTitle = "Tips";
constexpr int64_t kListLimit = 50;
constexpr size_t kMessagePreviewLength = 70;

std::string Arg(const Args& args, const char* name) {
    auto it = args.find(name);
    return it != args.end() ? it->second : std::string();
}

bool HasArg(const Args& args, const char* name) {
    return args.find(name) != args.end();
}

bool HasFlag(const Args& args, const char* name) {
    return Arg(args, name) == "true";
}

// A whole number, or nullopt when the flag is missing or isn't one.
std::optional<int64_t> IntArg(const Args& args, const char* name) {
    std::string text = Arg(args, name);
    if (text.empty()) return std::nullopt;
    try {
        size_t used = 0;
        int64_t value = std::stoll(text, &used);
        if (used == text.size()) return value;
    } catch (const std::exception&) {
    }
    return std::nullopt;
}

std::string Column(const KeyValueTable& row, std::string_view column) {
    auto it = row.find(std::string(column));
    return it != row.end() ? it->second : std::string();
}

int64_t NowUs(Transaction& transaction) {
    return std::stoll(transaction.RunSqlStatementReturningOneValue("SELECT now_us()"));
}

// A refusal, as the helper named it.
int Refused(const Feedback::FeedbackResult& result) {
    const std::string field = result.errorField.empty() ? "" : " (" + result.errorField + ")";
    Color::PrintError(result.errorCode + field + ": " + result.errorMessage);
    return 1;
}

// The queue as someone who works every domain, as an admin does.
Feedback::FeedbackWorker EveryDomain(int64_t personId) {
    return Feedback::FeedbackWorker{ personId, Feedback::FeedbackDomains{ true, true } };
}

// --person_id, naming someone who exists.
std::optional<int64_t> PersonArg(TestHelperContext& ctx, Transaction& transaction, const Args& args) {
    std::optional<int64_t> personId = IntArg(args, "person_id");
    if (!personId || TableHelpers::People(ctx.databaseHelper).GetPersonById(transaction, *personId).empty()) {
        Color::PrintError("No person with id " + Arg(args, "person_id"));
        return std::nullopt;
    }
    return personId;
}

// --target_type and --target_id, naming a listing that exists.
std::optional<Feedback::ListingTarget> TargetArg(
        TestHelperContext& ctx, Transaction& transaction, const Args& args) {
    std::optional<int64_t> id = IntArg(args, "target_id");
    std::optional<Feedback::ListingTarget> target =
        Feedback::ParseTarget(Arg(args, "target_type"), id.value_or(0));
    if (!target) {
        Color::PrintError("Give --target_type (venue, organization, place, service_listing, guide_page,"
                          " series or event) and --target_id");
        return std::nullopt;
    }
    if (!Feedback::ListingTargetHelper(ctx.databaseHelper).Exists(transaction, *target)) {
        Color::PrintError("No " + Arg(args, "target_type") + " with id " + Arg(args, "target_id"));
        return std::nullopt;
    }
    return target;
}

std::string Describe(Transaction& transaction, DatabaseHelper databaseHelper, const Feedback::ListingTarget& target) {
    return std::string(Feedback::TargetTypeName(target.type)) + " " + StringFromInt(target.id) + " ("
           + Feedback::ListingTargetHelper(databaseHelper).Name(transaction, target) + ")";
}

int RunCreateReport(TestHelperContext& ctx, Transaction& transaction, const Args& args) {
    const std::string kind = Arg(args, "kind");
    if (kind.empty()) {
        Color::PrintError("Give --kind: closed, moved, out_of_date, new_info, tip, owner_update or owner_confirmed");
        return 1;
    }
    Feedback::ReportRequest request;
    request.kind = kind;
    std::optional<Feedback::ListingTarget> target;
    if (HasArg(args, "target_type") || HasArg(args, "target_id")) {
        target = TargetArg(ctx, transaction, args);
        if (!target) return 1;
        Feedback::ListingTargetHelper listings(ctx.databaseHelper);
        request.targetType = std::string(Feedback::TargetTypeName(target->type));
        request.targetId = target->id;
        // As if sent from the listing's own page.
        request.pagePath = listings.PublicPath(transaction, *target);
        request.pageTitle = listings.Name(transaction, *target);
    } else {
        request.pagePath = std::string(kTipsPath);
        request.pageTitle = std::string(kTipsTitle);
    }
    // "Everything's still right" says nothing; the rest need words.
    request.message = HasArg(args, "message") ? Arg(args, "message")
                      : kind == DbSchema::kListingReportsKindOwnerConfirmed ? std::string()
                                                                             : std::string(kDefaultMessage);
    request.replyEmail = Arg(args, "reply_email");

    Feedback::ReportSender sender;
    sender.visitor = std::string(kVisitor);
    if (HasArg(args, "person_id")) {
        std::optional<int64_t> personId = PersonArg(ctx, transaction, args);
        if (!personId) return 1;
        sender.personId = *personId;
    }
    Feedback::VisitorRateLimiter signedOut(kFreshLimit, kFreshLimit, Feedback::kRateWindowUs);
    Feedback::VisitorRateLimiter member(
        kFreshLimit, Feedback::VisitorRateLimiter::kNoSiteWideCap, Feedback::kRateWindowUs);
    Feedback::FeedbackResult result = Feedback::ReportHelper(ctx.databaseHelper).Submit(
        transaction, *ctx.secretsHelper, request, sender, { signedOut, member }, NowUs(transaction));
    if (!result.ok) return Refused(result);

    const std::string from =
        sender.personId ? " from person " + StringFromInt(*sender.personId) : " signed out";
    Color::PrintSuccess(target ? "Created " + kind + " report " + StringFromInt(result.id) + " about "
                                     + Describe(transaction, ctx.databaseHelper, *target) + from
                               : "Created tip " + StringFromInt(result.id) + from);
    return 0;
}

int RunListReports(TestHelperContext& ctx, Transaction& transaction, const Args& args) {
    const std::string status = Arg(args, "status");
    if (!status.empty() && status != DbSchema::kListingReportsStatusNew
        && status != DbSchema::kListingReportsStatusResolved
        && status != DbSchema::kListingReportsStatusDismissed) {
        Color::PrintError("--status is new, resolved or dismissed (or leave it off for all)");
        return 1;
    }
    const KeyValueTableArray rows = Feedback::FeedbackQueueHelper(ctx.databaseHelper)
        .ListReports(transaction, EveryDomain(ctx.currentPersonId), status, HasFlag(args, "members_only"),
                     kListLimit, 0);
    std::cout << Color::kBold << "Reports and tips" << (status.empty() ? "" : " (" + status + ")")
              << Color::kReset << "\n";
    if (rows.empty()) {
        Color::PrintDim("(none — make one with create-report)");
        return 0;
    }
    for (const KeyValueTable& row : rows) {
        const std::string targetType = Column(row, "target_type");
        const std::string about = targetType.empty()
            ? "(a tip)"
            : targetType + " " + Column(row, "target_id") + " " + Column(row, "target_name");
        std::string from;
        if (Column(row, DbSchema::kListingReportsFromOwner) == "t") {
            from = ", from the owner";
        } else if (Column(row, DbSchema::kListingReportsFromMember) == "t") {
            from = ", from a member";
        }
        std::cout << "  " << std::left
                  << std::setw(7) << Column(row, DbSchema::kListingReportsId)
                  << std::setw(11) << Column(row, DbSchema::kListingReportsStatus)
                  << std::setw(17) << Column(row, DbSchema::kListingReportsKind)
                  << about << Color::kDim << from << Color::kReset << "\n";
        std::string message = Column(row, DbSchema::kListingReportsMessage);
        if (!message.empty()) {
            if (message.size() > kMessagePreviewLength) {
                message = message.substr(0, kMessagePreviewLength) + "…";
            }
            std::cout << "         " << Color::kDim << message << Color::kReset << "\n";
        }
    }
    Color::PrintDim(std::to_string(rows.size()) + " item(s), newest first.");
    return 0;
}

int RunResolveReport(TestHelperContext& ctx, Transaction& transaction, const Args& args) {
    if (ctx.currentPersonId <= 0) {
        Color::PrintError("Log in first: the decision records who made it");
        return 1;
    }
    std::optional<int64_t> id = IntArg(args, "id");
    if (!id) {
        Color::PrintError("Give --id, the report's number (list-reports shows it)");
        return 1;
    }
    const bool dismiss = HasFlag(args, "dismiss");
    Feedback::ResolveRequest request;
    request.outcome = std::string(dismiss ? Feedback::kReportOutcomeDismissed : Feedback::kReportOutcomeResolved);
    request.notes = Arg(args, "notes");
    request.stampVerified = HasFlag(args, "verify");
    request.notify = HasFlag(args, "notify");
    if (dismiss && request.stampVerified) {
        Color::PrintError("--verify marks the listing checked, which a dismissal never does");
        return 1;
    }
    Feedback::FeedbackResult result = Feedback::FeedbackQueueHelper(ctx.databaseHelper).Resolve(
        transaction, *ctx.secretsHelper, MailFor(ctx, transaction), *id, request, EveryDomain(ctx.currentPersonId),
        NowUs(transaction));
    if (!result.ok) return Refused(result);

    std::string done = (dismiss ? "Dismissed report " : "Resolved report ") + StringFromInt(*id);
    if (request.stampVerified) done += ", listing marked verified";
    if (request.notify) {
        done += result.emailed ? ", sender emailed" : ", no email went (no one to tell, or it failed)";
    }
    Color::PrintSuccess(done);
    return 0;
}

int RunCreateClaim(TestHelperContext& ctx, Transaction& transaction, const Args& args) {
    std::optional<int64_t> personId = PersonArg(ctx, transaction, args);
    if (!personId) return 1;
    std::optional<Feedback::ListingTarget> target = TargetArg(ctx, transaction, args);
    if (!target) return 1;
    Feedback::ClaimRequest request;
    request.targetType = std::string(Feedback::TargetTypeName(target->type));
    request.targetId = target->id;
    request.relationship = HasArg(args, "relationship")
        ? Arg(args, "relationship") : std::string(DbSchema::kListingClaimsRelationshipOwner);
    request.howToVerify = Arg(args, "how_to_verify");
    Feedback::FeedbackResult result =
        Feedback::ClaimHelper(ctx.databaseHelper).Submit(transaction, *personId, request);
    if (!result.ok) return Refused(result);
    Color::PrintSuccess("Created claim " + StringFromInt(result.id) + " by person " + StringFromInt(*personId)
                        + " on " + Describe(transaction, ctx.databaseHelper, *target)
                        + "; it waits for review-claim");
    return 0;
}

int RunReviewClaim(TestHelperContext& ctx, Transaction& transaction, const Args& args) {
    if (ctx.currentPersonId <= 0) {
        Color::PrintError("Log in first: the decision records who made it");
        return 1;
    }
    std::optional<int64_t> id = IntArg(args, "id");
    if (!id) {
        Color::PrintError("Give --id, the claim's number");
        return 1;
    }
    const std::string decision = Arg(args, "decision");
    Feedback::FeedbackResult result = Feedback::ClaimHelper(ctx.databaseHelper).Review(
        transaction, *ctx.secretsHelper, MailFor(ctx, transaction), *id, decision, Arg(args, "notes"),
        EveryDomain(ctx.currentPersonId));
    if (!result.ok) return Refused(result);
    const std::string done = decision == Feedback::kClaimDecisionApprove ? "Approved"
                             : decision == Feedback::kClaimDecisionReject ? "Rejected"
                                                                           : "Revoked";
    Color::PrintSuccess(done + " claim " + StringFromInt(*id)
                        + (result.emailed ? "; the claimant was emailed"
                                          : "; the email didn't go (an admin alert says why)"));
    return 0;
}

int RunSetEmailPace(TestHelperContext& ctx, Transaction& transaction, const Args& args) {
    int64_t personId = ctx.currentPersonId;
    if (HasArg(args, "person_id")) {
        std::optional<int64_t> given = PersonArg(ctx, transaction, args);
        if (!given) return 1;
        personId = *given;
    }
    if (personId <= 0) {
        Color::PrintError("Give --person_id, or log in");
        return 1;
    }
    Feedback::FeedbackNotifications notifications(ctx.databaseHelper);
    const std::string pace = Arg(args, "pace");
    if (pace.empty()) {
        Color::PrintError("Give --pace: every_item, hourly, daily or none (person " + StringFromInt(personId)
                          + "'s is " + notifications.GetEmailPace(transaction, personId) + ")");
        return 1;
    }
    Feedback::FeedbackResult result =
        notifications.SetEmailPace(transaction, personId, pace, NowUs(transaction));
    if (!result.ok) return Refused(result);
    Color::PrintSuccess("Person " + StringFromInt(personId) + " now hears about new items: " + pace);
    return 0;
}

}  // namespace

void RegisterFeedbackCommands(CommandRegistry& registry) {
    registry.Register({
        "create-report", "cr", "Feedback",
        "Send a report or tip through the site's checks, signed out or as a person",
        {{ "--kind", "closed, moved, out_of_date, new_info, tip, owner_update or owner_confirmed", true },
         { "--target_type", "venue, organization, place, service_listing, guide_page, series or event (not for a tip)", false },
         { "--target_id", "The listing's id", false },
         { "--message", "What they noticed (a stock line if left off)", false },
         { "--reply_email", "Where to tell them what we did", false },
         { "--person_id", "Send as this person (signed out if left off)", false }},
        RunCreateReport
    });

    registry.Register({
        "list-reports", "lr", "Feedback",
        "List the curators' queue of reports and tips, newest first",
        {{ "--status", "new, resolved or dismissed (all if left off)", false },
         { "--members_only", "Only what members sent", false }},
        RunListReports
    });

    registry.Register({
        "resolve-report", "rr", "Feedback",
        "Resolve or dismiss a new report or tip (needs a login)",
        {{ "--id", "The report's id", true },
         { "--dismiss", "Dismiss it instead", false },
         { "--verify", "Mark the listing verified today (resolving only)", false },
         { "--notify", "Email the sender, if there's an address", false },
         { "--notes", "What you checked and did", false }},
        RunResolveReport
    });

    registry.Register({
        "create-claim", "cc", "Feedback",
        "Claim a venue, organization, service listing or series for a person (a confirmed email)",
        {{ "--person_id", "Who claims it", true },
         { "--target_type", "venue, organization, service_listing or series", true },
         { "--target_id", "The listing's id", true },
         { "--relationship", "owner, manager, organizer, staff or other (owner if left off)", false },
         { "--how_to_verify", "How we can check", false }},
        RunCreateClaim
    });

    registry.Register({
        "review-claim", "rc", "Feedback",
        "Approve, reject or revoke a claim, emailing the claimant (needs a login)",
        {{ "--id", "The claim's id", true },
         { "--decision", "approve, reject or revoke", true },
         { "--notes", "What you checked", false }},
        RunReviewClaim
    });

    registry.Register({
        "set-email-pace", "ep", "Feedback",
        "Set how often a queue worker is emailed about new items",
        {{ "--person_id", "Whose pace (the logged-in person if left off)", false },
         { "--pace", "every_item, hourly, daily or none", true }},
        RunSetEmailPace
    });
}

}  // namespace TestHelper
