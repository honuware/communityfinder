#pragma once

#include <cstdint>
#include <string_view>

namespace TableHelpers {

// CM1 / CM2's shared target list: what a report, claim or recommendation is
// about. In the API a target is `target_type` + `target_id`; in the database
// it's one nullable FK column per type, named after it (`venue` → `venue_id`),
// identically in listing_reports and listing_claims. Feedback::ListingTarget
// (business_logic/feedback/listing_target.h) parses, checks and maps one; this
// is just the value, so the table helpers can take it.
enum class ListingTargetType {
    kVenue,
    kOrganization,
    kPlace,
    kServiceListing,
    kGuidePage,
    kSeries,
    kEvent,
};

struct ListingTargetRef {
    ListingTargetType type = ListingTargetType::kVenue;
    int64_t id = 0;
};

// The target's FK column, the same name in every CM1 / CM2 table.
constexpr std::string_view TargetColumn(ListingTargetType type) {
    switch (type) {
    case ListingTargetType::kVenue: return "venue_id";
    case ListingTargetType::kOrganization: return "organization_id";
    case ListingTargetType::kPlace: return "place_id";
    case ListingTargetType::kServiceListing: return "service_listing_id";
    case ListingTargetType::kGuidePage: return "guide_page_id";
    case ListingTargetType::kSeries: return "series_id";
    case ListingTargetType::kEvent: return "event_id";
    }
    return "";
}

// CM1 OQ5: what can be claimed at launch. listing_claims has a column for
// these four only.
constexpr bool IsClaimable(ListingTargetType type) {
    return type == ListingTargetType::kVenue || type == ListingTargetType::kOrganization ||
        type == ListingTargetType::kServiceListing || type == ListingTargetType::kSeries;
}

// Which curators' queue an item belongs to (CM1 pin-down 10, OQ1): whoever can
// edit what it's about. manage_events reaches events and series, manage_guide
// the guide's listings, and both reach venues and tips. Admins hold both.
struct FeedbackDomains {
    bool events = false;
    bool guide = false;

    bool Any() const { return events || guide; }
};

}  // namespace TableHelpers
