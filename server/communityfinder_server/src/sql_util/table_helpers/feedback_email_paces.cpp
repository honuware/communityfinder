#include "feedback_email_paces.h"

#include <string>

#include "util/types.h"

namespace TableHelpers {

namespace {

constexpr std::string_view kSqlGetForPerson =
    "SELECT * FROM feedback_email_paces WHERE person_id = $1";

// The UNIQUE on person_id is the conflict target.
constexpr std::string_view kSqlSetPace =
    "INSERT INTO feedback_email_paces (person_id, pace, told_through_us) VALUES ($1, $2, $3) "
    "ON CONFLICT (person_id) DO UPDATE SET pace = EXCLUDED.pace, updated_us = now_us()";

constexpr std::string_view kSqlStartFrom =
    "INSERT INTO feedback_email_paces (person_id, told_through_us) VALUES ($1, $2) "
    "ON CONFLICT (person_id) DO NOTHING";

constexpr std::string_view kSqlMoveToldThrough =
    "UPDATE feedback_email_paces SET told_through_us = $2, updated_us = now_us() "
    "WHERE person_id = $1";

constexpr std::string_view kSqlRecordSent =
    "UPDATE feedback_email_paces SET told_through_us = $2, last_sent_us = $3, "
    "updated_us = now_us() WHERE person_id = $1";

}  // namespace

FeedbackEmailPaces::FeedbackEmailPaces(DatabaseHelper databaseHelper)
    : databaseHelper_(databaseHelper) {
}

KeyValueTable FeedbackEmailPaces::GetForPerson(Transaction& transaction, int64_t personId) const {
    return transaction.RunSqlStatementReturningOneRow(kSqlGetForPerson, StringFromInt(personId));
}

void FeedbackEmailPaces::SetPace(
    Transaction& transaction, int64_t personId, std::string_view pace, int64_t nowUs) {
    transaction.RunSqlStatement(
        kSqlSetPace, StringFromInt(personId), std::string(pace), StringFromInt(nowUs));
}

KeyValueTable FeedbackEmailPaces::StartFrom(Transaction& transaction, int64_t personId, int64_t nowUs) {
    transaction.RunSqlStatement(kSqlStartFrom, StringFromInt(personId), StringFromInt(nowUs));
    return GetForPerson(transaction, personId);
}

void FeedbackEmailPaces::MoveToldThrough(
    Transaction& transaction, int64_t personId, int64_t toldThroughUs) {
    transaction.RunSqlStatement(
        kSqlMoveToldThrough, StringFromInt(personId), StringFromInt(toldThroughUs));
}

void FeedbackEmailPaces::RecordSent(
    Transaction& transaction, int64_t personId, int64_t toldThroughUs, int64_t sentUs) {
    transaction.RunSqlStatement(
        kSqlRecordSent, StringFromInt(personId), StringFromInt(toldThroughUs),
        StringFromInt(sentUs));
}

}  // namespace TableHelpers
