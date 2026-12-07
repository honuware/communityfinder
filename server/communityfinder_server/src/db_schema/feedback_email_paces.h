#pragma once

#include "sql_util/schema/database_info.h"

namespace DbSchema {

	// CM1 §1.3 — one row per queue worker (pin-down 12): how often they want
	// email about new items, and how far they've been told. A worker seen for
	// the first time starts from now, so nobody gets a backlog. Someone who
	// loses the permissions keeps the row, and the job skips them.
	inline constexpr std::string_view kFeedbackEmailPacesTable = "feedback_email_paces";
	inline constexpr std::string_view kFeedbackEmailPacesId = "id";
	// A real FK: the row goes when the account does.
	inline constexpr std::string_view kFeedbackEmailPacesPersonId = "person_id";
	inline constexpr std::string_view kFeedbackEmailPacesPace = "pace";
	// The newest item's created_us this worker has been told about.
	inline constexpr std::string_view kFeedbackEmailPacesToldThroughUs = "told_through_us";
	// When their last email went; 0 for never.
	inline constexpr std::string_view kFeedbackEmailPacesLastSentUs = "last_sent_us";
	inline constexpr std::string_view kFeedbackEmailPacesCreatedUs = "created_us";
	inline constexpr std::string_view kFeedbackEmailPacesUpdatedUs = "updated_us";

	// CM1 OQ4: each item, at most hourly, at most daily, or never.
	inline constexpr std::string_view kFeedbackEmailPacesPaceEveryItem = "every_item";
	inline constexpr std::string_view kFeedbackEmailPacesPaceHourly = "hourly";
	inline constexpr std::string_view kFeedbackEmailPacesPaceDaily = "daily";
	inline constexpr std::string_view kFeedbackEmailPacesPaceNone = "none";

	inline constexpr std::string_view kFeedbackEmailPacesPaceCheck = "feedback_email_paces_pace_check";

	void MakeFeedbackEmailPacesTable(DatabaseInfo databaseInfo);

}  // namespace DbSchema
