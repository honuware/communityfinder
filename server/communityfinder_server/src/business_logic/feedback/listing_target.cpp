#include "business_logic/feedback/listing_target.h"

#include <array>

#include "db_schema/venue_profiles.h"
#include "sql_util/database_access/transaction.h"
#include "util/types.h"

namespace Feedback {

namespace {

// Everything per type, in one place.
struct TypeInfo {
    ListingTargetType type;
    std::string_view apiName;
    std::string_view table;
    // The column a person reads it by.
    std::string_view nameColumn;
    // The page is pathPrefix + slug, or pathPrefix + id when it has no slug
    // path, or just pathPrefix when every row shares one page.
    std::string_view pathPrefix;
    enum class PathKey { kSlug, kId, kNone } pathKey;
    bool hasVerifiedStamp;
    bool events;
    bool guide;
};

constexpr std::array<TypeInfo, 7> kTypes = { {
    { ListingTargetType::kVenue, "venue", "venues", "name",
      "/guide/venues/by-id/", TypeInfo::PathKey::kId, true, true, true },
    { ListingTargetType::kOrganization, "organization", "organizations", "name",
      "/guide/orgs/", TypeInfo::PathKey::kSlug, true, false, true },
    { ListingTargetType::kPlace, "place", "places", "name",
      "/guide/places/", TypeInfo::PathKey::kSlug, true, false, true },
    { ListingTargetType::kServiceListing, "service_listing", "service_listings", "name",
      "/guide/services", TypeInfo::PathKey::kNone, true, false, true },
    { ListingTargetType::kGuidePage, "guide_page", "guide_pages", "title",
      "/guide/pages/", TypeInfo::PathKey::kSlug, true, false, true },
    { ListingTargetType::kSeries, "series", "series", "title",
      "/events/series/", TypeInfo::PathKey::kSlug, true, true, false },
    { ListingTargetType::kEvent, "event", "events", "title",
      "/events/", TypeInfo::PathKey::kId, false, true, false },
} };

const TypeInfo& InfoFor(ListingTargetType type) {
    for (const TypeInfo& info : kTypes) {
        if (info.type == type) return info;
    }
    return kTypes[0];  // unreachable: kTypes lists every enumerator
}

std::string Column(const KeyValueTable& row, std::string_view column) {
    auto it = row.find(std::string(column));
    return it == row.end() ? std::string() : it->second;
}

}  // namespace

std::string_view TargetTypeName(ListingTargetType type) {
    return InfoFor(type).apiName;
}

std::optional<ListingTargetType> ParseTargetType(std::string_view text) {
    for (const TypeInfo& info : kTypes) {
        if (info.apiName == text) return info.type;
    }
    return std::nullopt;
}

std::optional<ListingTarget> ParseTarget(std::string_view typeText, int64_t id) {
    std::optional<ListingTargetType> type = ParseTargetType(typeText);
    if (!type || id <= 0) {
        return std::nullopt;
    }
    return ListingTarget{ *type, id };
}

std::string_view ColumnFor(ListingTargetType type) {
    return TableHelpers::TargetColumn(type);
}

FeedbackDomains DomainsFor(const std::optional<ListingTarget>& target) {
    if (!target) {
        return FeedbackDomains{ true, true };
    }
    const TypeInfo& info = InfoFor(target->type);
    return FeedbackDomains{ info.events, info.guide };
}

std::optional<ListingTarget> TargetOfRow(const KeyValueTable& row) {
    for (const TypeInfo& info : kTypes) {
        const std::string value = Column(row, ColumnFor(info.type));
        if (!value.empty()) {
            return ListingTarget{ info.type, std::stoll(value) };
        }
    }
    return std::nullopt;
}

ListingTargetHelper::ListingTargetHelper(DatabaseHelper databaseHelper)
    : databaseHelper_(databaseHelper) {}

bool ListingTargetHelper::Exists(Transaction& transaction, const ListingTarget& target) const {
    return transaction.RunSqlStatementReturningOneValue(
        "SELECT EXISTS (SELECT 1 FROM " + std::string(InfoFor(target.type).table) +
            " WHERE id = $1)",
        StringFromInt(target.id)) == "t";
}

bool ListingTargetHelper::IsHealth(Transaction& transaction, const ListingTarget& target) const {
    if (target.type != ListingTargetType::kServiceListing) {
        return false;
    }
    return transaction.RunSqlStatementReturningOneValue(
        "SELECT EXISTS (SELECT 1 FROM service_listings WHERE id = $1 AND is_health)",
        StringFromInt(target.id)) == "t";
}

std::string ListingTargetHelper::Name(Transaction& transaction, const ListingTarget& target) const {
    const TypeInfo& info = InfoFor(target.type);
    KeyValueTable row = transaction.RunSqlStatementReturningOneRow(
        "SELECT " + std::string(info.nameColumn) + " AS name FROM " + std::string(info.table) +
            " WHERE id = $1",
        StringFromInt(target.id));
    return Column(row, "name");
}

std::string ListingTargetHelper::PublicPath(Transaction& transaction, const ListingTarget& target) const {
    const TypeInfo& info = InfoFor(target.type);
    if (!Exists(transaction, target)) {
        return "";
    }
    switch (info.pathKey) {
    case TypeInfo::PathKey::kNone:
        return std::string(info.pathPrefix);
    case TypeInfo::PathKey::kId:
        return std::string(info.pathPrefix) + StringFromInt(target.id);
    case TypeInfo::PathKey::kSlug:
        break;
    }
    KeyValueTable row = transaction.RunSqlStatementReturningOneRow(
        "SELECT slug FROM " + std::string(info.table) + " WHERE id = $1", StringFromInt(target.id));
    return std::string(info.pathPrefix) + Column(row, "slug");
}

bool ListingTargetHelper::StampVerified(
    Transaction& transaction, const ListingTarget& target, int64_t nowUs) const {
    const TypeInfo& info = InfoFor(target.type);
    if (!info.hasVerifiedStamp) {
        return false;
    }
    const bool stamped = !transaction.RunSqlStatementReturningOneRow(
        "UPDATE " + std::string(info.table) +
            " SET last_verified_at_us = $2, updated_us = now_us() WHERE id = $1 RETURNING id",
        StringFromInt(target.id), StringFromInt(nowUs)).empty();
    if (stamped && target.type == ListingTargetType::kVenue) {
        // The page shows the older of the venue's stamp and its profile's.
        transaction.RunSqlStatement(
            "UPDATE " + std::string(DbSchema::kVenueProfilesTable) + " SET " +
                std::string(DbSchema::kVenueProfilesLastVerifiedAtUs) + " = $2, " +
                std::string(DbSchema::kVenueProfilesUpdatedUs) + " = now_us() WHERE " +
                std::string(DbSchema::kVenueProfilesVenueId) + " = $1",
            StringFromInt(target.id), StringFromInt(nowUs));
    }
    return stamped;
}

std::optional<ListingTarget> ListingTargetHelper::SeriesOf(
    Transaction& transaction, const ListingTarget& target) const {
    if (target.type != ListingTargetType::kEvent) {
        return std::nullopt;
    }
    KeyValueTable row = transaction.RunSqlStatementReturningOneRow(
        "SELECT series_id FROM events WHERE id = $1", StringFromInt(target.id));
    const std::string seriesId = Column(row, "series_id");
    if (seriesId.empty()) {
        return std::nullopt;
    }
    return ListingTarget{ ListingTargetType::kSeries, std::stoll(seriesId) };
}

}  // namespace Feedback
