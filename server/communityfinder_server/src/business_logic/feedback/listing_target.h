#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_common.h"
#include "sql_util/table_helpers/listing_target_ref.h"

class Transaction;

namespace Feedback {

// CM1 §3.2 (shared with CM2) — what a report, claim or recommendation is about.
// In the API: `target_type` + `target_id`, the type one of venue,
// organization, place, service_listing, guide_page, series, event. In the
// database: the type's own nullable FK column (ColumnFor).
using ListingTarget = TableHelpers::ListingTargetRef;
using ListingTargetType = TableHelpers::ListingTargetType;
using FeedbackDomains = TableHelpers::FeedbackDomains;

// The API name of a type ("service_listing"), and back. Exact and lower-case.
std::string_view TargetTypeName(ListingTargetType type);
std::optional<ListingTargetType> ParseTargetType(std::string_view text);

// A target from the API's two fields: a known type and a positive id. Says
// nothing about whether the row exists (ListingTargetHelper::Exists).
std::optional<ListingTarget> ParseTarget(std::string_view typeText, int64_t id);

// The FK column, the same in listing_reports, listing_claims and CM2's tables.
std::string_view ColumnFor(ListingTargetType type);

// Pin-down 10: whoever can edit it. manage_events for events and series,
// manage_guide for organizations, places, service listings and guide pages,
// either for venues. No target (a tip) is either's too.
FeedbackDomains DomainsFor(const std::optional<ListingTarget>& target);

// The target a report or claim row names: its one non-empty target column, or
// nullopt for a tip.
std::optional<ListingTarget> TargetOfRow(const KeyValueTable& row);

// The reads and the one write that need the listing's own row. Table and
// column names come from the type, never from input.
class ListingTargetHelper {
public:
    explicit ListingTargetHelper(DatabaseHelper databaseHelper);

    bool Exists(Transaction& transaction, const ListingTarget& target) const;

    // A service listing with is_health set (pin-down 11). False for anything
    // else, or a missing row.
    bool IsHealth(Transaction& transaction, const ListingTarget& target) const;

    // The listing's name or title, for the queue and the emails. "" when the
    // row is gone.
    std::string Name(Transaction& transaction, const ListingTarget& target) const;

    // Its public page, site-relative: /guide/orgs/<slug>, /events/12. A venue
    // goes through /guide/venues/by-id/<id>, which finds its profile. Every
    // service listing shares /guide/services. "" when the row is gone.
    std::string PublicPath(Transaction& transaction, const ListingTarget& target) const;

    // GD1 §5's human verification act (pin-down 9): sets last_verified_at_us
    // to nowUs on the listing's row. A venue report stamps the venue row and
    // its guide profile, if it has one: the venue's page shows the older of
    // the two stamps, so stamping only the venue would leave the page's
    // "Verified" month where it was. Events have no stamp, so an event is a
    // no-op; false then, and when the row is gone.
    bool StampVerified(Transaction& transaction, const ListingTarget& target, int64_t nowUs) const;

    // An event's series, if it has one (pin-down 8: a series claim covers its
    // dates). nullopt for anything but an event.
    std::optional<ListingTarget> SeriesOf(Transaction& transaction, const ListingTarget& target) const;

private:
    DatabaseHelper databaseHelper_;
};

}  // namespace Feedback
