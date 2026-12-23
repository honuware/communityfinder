#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "adult_visibility.h"
#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_common.h"

namespace TableHelpers {

// CM3 — the owner of the photo a row shows, on every GetPhotoOwners row (here
// and Series::GetPhotoOwners): a table name and a row id, both "" when no
// candidate has a photo.
inline constexpr std::string_view kPhotoOwnerTable = "photo_table";
inline constexpr std::string_view kPhotoOwnerId = "photo_id";

// EV1 Slice 3 — CRUD for events, one row per dated occurrence. Single-table
// reads only: venue, series and category/scene-tag resolution is EventHelper's
// job (business_logic), batched through the other helpers.
class Events {
public:
    explicit Events(DatabaseHelper databaseHelper);
    Events(const Events&) = default;
    Events& operator=(const Events&) = default;
    ~Events() = default;

    // CREATE — throws when (source_id, external_key) is already taken. Events
    // with a NULL source_id or external_key never collide.
    int64_t AddEvent(Transaction& transaction, const KeyValueTable& values);

    // READ — empty when there is no such event.
    KeyValueTable GetEvent(Transaction& transaction, int64_t id) const;

    // READ — GetEvent, holding the row's lock until the transaction ends. EV4's
    // sweeps re-read each event this way before changing it, so a curator's
    // decision that landed after the sweep's scan is seen, not overwritten. A
    // submitted date's submission is locked first
    // (EventSubmissions::GetSubmissionForUpdate), keeping the lock order.
    KeyValueTable GetEventForUpdate(Transaction& transaction, int64_t id);

    // READ — the ingest's match: the event a source already gave this key, or
    // empty when it is new.
    KeyValueTable GetEventBySourceAndExternalKey(
        Transaction& transaction, int64_t sourceId, std::string_view externalKey) const;

    // READ — a series' instances in every status, ordered by start then id. The
    // caller picks the statuses and window it shows.
    KeyValueTableArray GetEventsBySeries(Transaction& transaction, int64_t seriesId) const;

    // READ — the review queue: pending events, soonest first (then id).
    KeyValueTableArray GetPendingEvents(Transaction& transaction) const;

    // READ — EV3: one submission's dates in every status, ordered by start then
    // id.
    KeyValueTableArray GetEventsBySubmission(
        Transaction& transaction, int64_t submissionId) const;

    // READ — EV3: many submissions' dates in one query ("My submissions", the
    // grouped queue), ordered by submission, then start, then id. Empty input,
    // empty result.
    KeyValueTableArray GetEventsBySubmissions(
        Transaction& transaction, const std::vector<int64_t>& submissionIds) const;

    // READ — EV3's pending-dates rate limit: how many dates are still waiting
    // for review across every submission the person sent. Counted through the
    // submission, not created_by_person_id, so an admin's own ingested or
    // hand-entered pending events never count against their submissions.
    int64_t CountPendingSubmittedBy(Transaction& transaction, int64_t personId) const;

    // READ — events in any of `statuses` starting in [fromUs, toUs), ordered by
    // start then id. Shaped for the (status, starts_at_us) index. The public
    // calendar passes approved + archived (EV4); EV3's duplicate-hint scan,
    // approved. No statuses, no rows. 18+ events only when `visibility` lists
    // them (EV7), decided in the query, so a limit counts what's shown.
    KeyValueTableArray GetEventsStartingBetween(
        Transaction& transaction, int64_t fromUs, int64_t toUs,
        const std::vector<std::string_view>& statuses,
        AdultVisibility visibility = AdultVisibility::kHide) const;

    // READ — EV4 §10's past-events list: events in any of `statuses` that
    // started before `startedBeforeUs` and END at or after `endingSinceUs`,
    // newest start first (then id, descending). An event with no end ends
    // `defaultDurationUs` after its start. No statuses, no rows. `visibility` as
    // in GetEventsStartingBetween.
    KeyValueTableArray GetStartedBeforeEndingSince(
        Transaction& transaction, int64_t startedBeforeUs, int64_t endingSinceUs,
        int64_t defaultDurationUs, const std::vector<std::string_view>& statuses,
        AdultVisibility visibility = AdultVisibility::kHide) const;

    // READ — EV4's archive sweep: approved events that ENDED before `cutoffUs`,
    // oldest start first, at most `limit`. An event with no end ends
    // `defaultDurationUs` after its start (the ICS default). Only events that
    // also started before the cutoff qualify, so a bad end time before the start
    // can't archive a future event.
    KeyValueTableArray GetApprovedEndedBefore(
        Transaction& transaction, int64_t cutoffUs, int64_t defaultDurationUs,
        int64_t limit) const;

    // READ — EV4's expiry sweep: pending events that STARTED before `nowUs`,
    // oldest first, at most `limit`.
    KeyValueTableArray GetPendingStartedBefore(
        Transaction& transaction, int64_t nowUs, int64_t limit) const;

    // READ — CM3 Phase 2 §9, the curator's event finder: events in EVERY status
    // whose title contains `searchText`, ignoring case. A %, _ or \ in it is
    // taken literally. At most `limit`, in two runs:
    //   - first those that haven't ended by `nowUs` (one still running counts),
    //     soonest start first;
    //   - then those that have, most recent start first.
    // Ties go by id. An event with no end ends `defaultDurationUs` after its
    // start.
    KeyValueTableArray FindByTitle(
        Transaction& transaction, std::string_view searchText, int64_t nowUs,
        int64_t defaultDurationUs, int64_t limit) const;

    // READ — the finder's "Coming up" list: events in EVERY status that haven't
    // ended by `nowUs`, soonest start first (then id), at most `limit`. The
    // same end rule as FindByTitle.
    KeyValueTableArray GetNotEndedBy(
        Transaction& transaction, int64_t nowUs, int64_t defaultDurationUs,
        int64_t limit) const;

    // READ — CM3's photo picker: whose photo each event shows (its own, else its
    // series', else its venue's), in one query against honuware's
    // table_item_photos. Each row has `id`, kPhotoOwnerTable and kPhotoOwnerId,
    // ordered by id. Unknown ids are skipped; empty input, empty result.
    KeyValueTableArray GetPhotoOwners(
        Transaction& transaction, const std::vector<int64_t>& eventIds) const;

    // UPDATE — bumps updated_us. A value of "NULL" clears a nullable column.
    void UpdateEvent(Transaction& transaction, int64_t id, const KeyValueTable& updates);

private:
    DatabaseHelper databaseHelper_;
};

}  // namespace TableHelpers
