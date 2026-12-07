#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "business_logic/feedback/feedback_result.h"
#include "business_logic/feedback/listing_target.h"
#include "sql_util/database_access/database_helper.h"
#include "util/mail/mail_helper.h"

class Transaction;

namespace Secrets {
class SecretsHelper;
}

namespace Feedback {

// CM1 §3.6 — telling the queue's workers (pin-down 12), and the nightly
// clean-up (pin-down 13).

inline constexpr int64_t kHourUs = 60LL * 60LL * 1'000'000LL;
inline constexpr int64_t kDayUs = 24LL * kHourUs;

// Someone who works the queue: holds manage_events or manage_guide through a
// role and has a confirmed email.
struct QueueWorker {
    int64_t personId = 0;
    std::string name;
    std::string email;
    FeedbackDomains domains;
};

// One new thing a worker hears about. Never the sender's address or words.
struct NewItem {
    std::string kind;  // a report kind, or "claim"
    std::string listingName;  // "" for a tip
    int64_t createdUs = 0;
};

struct NotificationCounts {
    int64_t workers = 0;
    int64_t emailsSent = 0;
    int64_t emailsFailed = 0;
    int64_t itemsTold = 0;
};

struct PurgeCounts {
    int64_t deleted = 0;
    int64_t keepDays = 0;
};

struct WorkerEmail {
    std::string subject;
    std::string bodyHtml;  // already NormalizeCrLf'd
};

// One item's email (`every_item`), or a list (`hourly` and `daily`). Kinds,
// counts and listing names, a link to /admin/feedback, and the pace they chose
// (`pace`, a feedback_email_paces value), so a one-item hourly email doesn't
// say "for each new item".
WorkerEmail RenderWorkerEmail(const std::vector<NewItem>& items, std::string_view pace,
                              std::string_view siteName, std::string_view siteUrl);

class FeedbackNotifications {
public:
    explicit FeedbackNotifications(DatabaseHelper databaseHelper);

    // Everyone who works the queue, each once, in id order, with the domains
    // their permissions reach.
    std::vector<QueueWorker> Workers(Transaction& transaction) const;

    // The worker's own pace: their row's, or the default (hourly) before
    // they've chosen.
    std::string GetEmailPace(Transaction& transaction, int64_t personId) const;

    // BAD_VALUE for anything but every_item, hourly, daily or none.
    FeedbackResult SetEmailPace(
        Transaction& transaction, int64_t personId, std::string_view pace, int64_t nowUs);

    // The every-five-minutes job: for each worker, the new items in their
    // domains since their stamp, sent per their pace, then the stamps move.
    // A worker seen for the first time starts from now. photo_removal items
    // never appear (CM3's email has gone already). A failed email raises an
    // admin alert and still moves that worker's stamps, so it isn't retried
    // every five minutes.
    NotificationCounts RunFeedbackNotifications(
        Transaction& transaction,
        Secrets::SecretsHelper& secrets,
        const ::Mail::MailHelperPtr& mailHelper,
        int64_t nowUs);

    // The daily job: deletes resolved and dismissed reports decided longer
    // ago than the keeping period. New reports and every claim stay.
    PurgeCounts PurgeOldFeedback(
        Transaction& transaction, Secrets::SecretsHelper& secrets, int64_t nowUs);

private:
    DatabaseHelper databaseHelper_;
};

}  // namespace Feedback
