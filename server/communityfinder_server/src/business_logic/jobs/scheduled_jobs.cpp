#include "business_logic/jobs/scheduled_jobs.h"

#include <string>

#include "business_logic/events/submission_helper.h"
#include "business_logic/feedback/feedback_notifications.h"
#include "business_logic/jobs/event_lifecycle_jobs.h"

namespace Jobs {

namespace {

int64_t NowUs(Transaction& transaction) {
    return std::stoll(transaction.RunSqlStatementReturningOneValue("SELECT now_us()"));
}

Json::Value ArchivePastEvents(Transaction& transaction, DatabaseHelper databaseHelper) {
    ArchiveResult archive = EventLifecycleJobs(databaseHelper)
        .ArchivePastEvents(transaction, NowUs(transaction), kEventSweepBatchLimit);
    return Json::Value(Json::JsonObject{
        { "archived", Json::Value(archive.archived) },
    });
}

Json::Value ExpireUnreviewedEvents(Transaction& transaction, DatabaseHelper databaseHelper,
                                   Secrets::SecretsHelper& secrets,
                                   const ::Mail::MailHelperPtr& mailHelper) {
    ExpireResult expire = EventLifecycleJobs(databaseHelper)
        .ExpireUnreviewedEvents(transaction, NowUs(transaction), kEventSweepBatchLimit);
    // A send that fails records an admin alert (which the digest mails) and
    // never fails the job.
    Events::SubmissionHelper submissionHelper(databaseHelper);
    int64_t emailsSent = 0;
    for (const Events::DecisionNotice& notice : expire.submissionNotices) {
        if (submissionHelper.SendDecisionNotice(transaction, secrets, mailHelper, notice)) {
            ++emailsSent;
        }
    }
    return Json::Value(Json::JsonObject{
        { "expired", Json::Value(expire.expired) },
        { "decision_emails_sent", Json::Value(emailsSent) },
    });
}

// A failed email raises an admin alert and never fails the job.
Json::Value NotifyFeedbackQueue(Transaction& transaction, DatabaseHelper databaseHelper,
                                Secrets::SecretsHelper& secrets,
                                const ::Mail::MailHelperPtr& mailHelper) {
    const Feedback::NotificationCounts counts = Feedback::FeedbackNotifications(databaseHelper)
        .RunFeedbackNotifications(transaction, secrets, mailHelper, NowUs(transaction));
    return Json::Value(Json::JsonObject{
        { "workers", Json::Value(counts.workers) },
        { "emails_sent", Json::Value(counts.emailsSent) },
        { "emails_failed", Json::Value(counts.emailsFailed) },
        { "items_told", Json::Value(counts.itemsTold) },
    });
}

Json::Value PurgeOldFeedback(Transaction& transaction, DatabaseHelper databaseHelper,
                             Secrets::SecretsHelper& secrets) {
    const Feedback::PurgeCounts counts = Feedback::FeedbackNotifications(databaseHelper)
        .PurgeOldFeedback(transaction, secrets, NowUs(transaction));
    return Json::Value(Json::JsonObject{
        { "deleted", Json::Value(counts.deleted) },
        { "keep_days", Json::Value(counts.keepDays) },
    });
}

}  // namespace

const std::vector<std::string_view>& ScheduledJobNames() {
    static const std::vector<std::string_view> names = {
        kJobArchivePastEvents,
        kJobExpireUnreviewedEvents,
        kJobNotifyFeedbackQueue,
        kJobPurgeOldFeedback,
        kJobCleanupExpiredTokens,
        kJobCleanupLoginAttempts,
        kJobCleanupScaledPhotos,
        kJobCleanupIdempotencyKeys,
        kJobNotifyAdminAlerts,
    };
    return names;
}

std::optional<Json::Value> RunScheduledJob(
    Transaction& transaction,
    DatabaseHelper databaseHelper,
    Secrets::SecretsHelper& secrets,
    const ::Mail::MailHelperPtr& mailHelper,
    std::string_view jobName) {
    if (jobName == kJobArchivePastEvents) {
        return ArchivePastEvents(transaction, databaseHelper);
    }
    if (jobName == kJobExpireUnreviewedEvents) {
        return ExpireUnreviewedEvents(transaction, databaseHelper, secrets, mailHelper);
    }
    if (jobName == kJobNotifyFeedbackQueue) {
        return NotifyFeedbackQueue(transaction, databaseHelper, secrets, mailHelper);
    }
    if (jobName == kJobPurgeOldFeedback) {
        return PurgeOldFeedback(transaction, databaseHelper, secrets);
    }
    // The rest are honuware's; it answers nullopt for a name it doesn't know.
    return PlatformJobs::RunPlatformJob(transaction, databaseHelper, secrets, mailHelper, jobName);
}

}  // namespace Jobs
