#pragma once

#include <cstdint>
#include <string_view>

#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_common.h"

namespace TableHelpers {

// CM1 §2.3 — each queue worker's email pace and stamps (pin-down 12). One row
// per person; the job reads and moves the stamps, the worker sets the pace.
class FeedbackEmailPaces {
public:
    explicit FeedbackEmailPaces(DatabaseHelper databaseHelper);
    FeedbackEmailPaces(const FeedbackEmailPaces&) = default;
    FeedbackEmailPaces& operator=(const FeedbackEmailPaces&) = default;
    ~FeedbackEmailPaces() = default;

    // READ — empty when the person has no row yet.
    KeyValueTable GetForPerson(Transaction& transaction, int64_t personId) const;

    // CREATE or UPDATE — the worker's own choice. A first row starts its stamp
    // at nowUs, so choosing a pace never brings a backlog. Throws on an unknown
    // pace (the CHECK).
    void SetPace(Transaction& transaction, int64_t personId, std::string_view pace, int64_t nowUs);

    // CREATE — the job meeting a worker for the first time: the default pace,
    // told through nowUs. Leaves an existing row alone. Returns the row.
    KeyValueTable StartFrom(Transaction& transaction, int64_t personId, int64_t nowUs);

    // UPDATE — the worker has been told through toldThroughUs without an
    // email (the `none` pace, or nothing new).
    void MoveToldThrough(Transaction& transaction, int64_t personId, int64_t toldThroughUs);

    // UPDATE — an email went at sentUs, covering items through toldThroughUs.
    void RecordSent(
        Transaction& transaction, int64_t personId, int64_t toldThroughUs, int64_t sentUs);

private:
    DatabaseHelper databaseHelper_;
};

}  // namespace TableHelpers
