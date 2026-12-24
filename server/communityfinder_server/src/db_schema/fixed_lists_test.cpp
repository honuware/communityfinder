#include "fixed_lists.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "event_submissions.h"
#include "freshness.h"
#include "guide_links.h"
#include "guide_pages.h"
#include "listing_reports.h"
#include "make_database_info.h"
#include "organizations.h"
#include "series.h"

namespace DbSchema {
namespace {

using Values = std::vector<std::string>;

std::vector<FixedList> AppFixedLists(std::string_view table) {
	return FixedLists(MakeDatabaseInfo("fixed_lists_test"), { table });
}

std::vector<std::string> ColumnsOf(const std::vector<FixedList>& lists) {
	std::vector<std::string> columns;
	for (const FixedList& list : lists) columns.push_back(list.column);
	return columns;
}

// The lists of a made-up table whose only check on `kind` is `expression`.
std::vector<FixedList> ListsOfCheck(std::string_view expression) {
	DatabaseInfo databaseInfo("fixed_lists_test");
	databaseInfo.AddTable("things");
	databaseInfo.AddColumnPrimaryKey("things", "id", DB_TYPE_BIGSERIAL);
	databaseInfo.AddColumnSimple("things", "kind", DB_TYPE_STRING);
	databaseInfo.AddColumnSimple("things", "kind_of", DB_TYPE_STRING);
	databaseInfo.AddCheckConstraint("things", "things_check", expression);
	return FixedLists(databaseInfo, { "things" });
}

TEST(FixedListsTest, OrganizationsGiveTheirThreeListsInOrder) {
	const std::vector<FixedList> lists = AppFixedLists(kOrganizationsTable);
	ASSERT_EQ(ColumnsOf(lists),
		(std::vector<std::string>{ "org_kind", "status", "volatility_tier" }));

	EXPECT_EQ(lists[0].table, kOrganizationsTable);
	EXPECT_EQ(lists[0].values,
		(Values{ std::string(kOrganizationsOrgKindSportsLeague),
			std::string(kOrganizationsOrgKindChorusPerformance),
			std::string(kOrganizationsOrgKindClubHobby),
			std::string(kOrganizationsOrgKindRecovery),
			std::string(kOrganizationsOrgKindFaith),
			std::string(kOrganizationsOrgKindProfessional),
			std::string(kOrganizationsOrgKindCommunitySupport),
			std::string(kOrganizationsOrgKindSocialMeetup) }));
	EXPECT_EQ(lists[1].values,
		(Values{ std::string(kFreshnessStatusOpen), std::string(kFreshnessStatusClosed),
			std::string(kFreshnessStatusMoved), std::string(kFreshnessStatusSeasonal),
			std::string(kFreshnessStatusUnverified) }));
	EXPECT_EQ(lists[2].values,
		(Values{ std::string(kVolatilityTierWeekly), std::string(kVolatilityTierMonthly),
			std::string(kVolatilityTierQuarterly), std::string(kVolatilityTierSemiannual),
			std::string(kVolatilityTierAnnual) }));
	for (const FixedList& list : lists) EXPECT_FALSE(list.nullable) << list.column;
}

// guide_links_exactly_one_parent, guide_pages_adult_section_check and series'
// video address check are about something other than one column's values.
TEST(FixedListsTest, ChecksOfAnotherShapeGiveNothing) {
	EXPECT_EQ(ColumnsOf(AppFixedLists(kGuideLinksTable)),
		(std::vector<std::string>{ std::string(kGuideLinksPlatform) }));
	EXPECT_EQ(ColumnsOf(AppFixedLists(kGuidePagesTable)),
		(std::vector<std::string>{ std::string(kGuidePagesSection),
			std::string(kGuidePagesStatus), std::string(kGuidePagesVolatilityTier) }));
	EXPECT_EQ(ColumnsOf(AppFixedLists(kSeriesTable)),
		(std::vector<std::string>{ std::string(kSeriesStatus),
			std::string(kSeriesVolatilityTier) }));
}

// `effective_date_us IS NULL OR kind IN (...)` names fewer kinds than there are.
// Only kind's own check may say what kind can be.
TEST(FixedListsTest, AReportsKindComesOnlyFromItsOwnCheck) {
	int kindLists = 0;
	for (const FixedList& list : AppFixedLists(kListingReportsTable)) {
		if (list.column != kListingReportsKind) continue;
		++kindLists;
		EXPECT_EQ(list.values.size(), 8u);
	}
	EXPECT_EQ(kindLists, 1);
}

TEST(FixedListsTest, ANullableColumnIsMarked) {
	const std::vector<FixedList> lists = AppFixedLists(kEventSubmissionsTable);
	const auto rejectReason = std::find_if(lists.begin(), lists.end(), [](const FixedList& list) {
		return list.column == kEventSubmissionsRejectReason;
	});
	ASSERT_NE(rejectReason, lists.end());
	EXPECT_TRUE(rejectReason->nullable);
	EXPECT_FALSE(rejectReason->values.empty());
}

TEST(FixedListsTest, ReadsQuotesAndSpacing) {
	const std::vector<FixedList> lists = ListsOfCheck("kind IN ('it''s','b (c), d' , '')");
	ASSERT_EQ(lists.size(), 1u);
	EXPECT_EQ(lists[0].values, (Values{ "it's", "b (c), d", "" }));

	// A column whose name starts with another's is not that other.
	const std::vector<FixedList> longer = ListsOfCheck("kind_of IN ('a')");
	ASSERT_EQ(longer.size(), 1u);
	EXPECT_EQ(longer[0].column, "kind_of");
}

TEST(FixedListsTest, AnythingMoreThanOneListIsIgnored) {
	for (std::string_view expression :
		 { "kind IN ('a', 'b') OR kind_of = 'c'", "kind IS NULL OR kind IN ('a')",
		   "kind NOT IN ('a')", "kind IN ('a', 1)", "kind IN ('a'", "kind IN ()",
		   "kind IN ('a',)", "kind IN ('a", "other IN ('a')", "(kind IN ('a'))" }) {
		EXPECT_TRUE(ListsOfCheck(expression).empty()) << expression;
	}
}

}  // namespace
}  // namespace DbSchema
