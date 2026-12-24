#include "fixed_lists.h"

#include <cstddef>
#include <optional>
#include <utility>

namespace DbSchema {

	namespace {

		void SkipSpaces(std::string_view text, std::size_t& at) {
			while (at < text.size() && text[at] == ' ') ++at;
		}

		// 'a value', with a doubled quote standing for one.
		std::optional<std::string> ReadQuoted(std::string_view text, std::size_t& at) {
			if (at >= text.size() || text[at] != '\'') return std::nullopt;
			std::string value;
			for (++at; at < text.size(); ++at) {
				if (text[at] != '\'') {
					value += text[at];
				} else if (at + 1 < text.size() && text[at + 1] == '\'') {
					value += '\'';
					++at;
				} else {
					++at;
					return value;
				}
			}
			return std::nullopt;
		}

		// The values of `column IN ('a', 'b', ...)`, or nothing when the
		// expression is anything else or anything more.
		std::optional<std::vector<std::string>> ReadInList(
			std::string_view expression, std::string_view column) {
			if (!expression.starts_with(column)) return std::nullopt;
			std::size_t at = column.size();
			constexpr std::string_view kIn = " IN (";
			if (expression.substr(at, kIn.size()) != kIn) return std::nullopt;
			at += kIn.size();

			std::vector<std::string> values;
			while (true) {
				SkipSpaces(expression, at);
				std::optional<std::string> value = ReadQuoted(expression, at);
				if (!value) return std::nullopt;
				values.push_back(std::move(*value));
				SkipSpaces(expression, at);
				if (at >= expression.size()) return std::nullopt;
				const char next = expression[at++];
				if (next == ')') break;
				if (next != ',') return std::nullopt;
			}
			SkipSpaces(expression, at);
			if (at != expression.size()) return std::nullopt;
			return values;
		}

	}  // namespace

	std::vector<FixedList> FixedLists(
		const DatabaseInfo& databaseInfo, const std::vector<std::string_view>& tables) {
		std::vector<FixedList> lists;
		for (std::string_view table : tables) {
			const TableInfo& tableInfo = databaseInfo.GetTableInfo(table);
			for (const TableCheckConstraint& check : tableInfo.GetTableCheckConstraints()) {
				for (const ColumnInfo& column : tableInfo.GetColumns()) {
					auto values = ReadInList(check.expression, column.GetColumnName());
					if (!values) continue;
					lists.push_back({ std::string(table), column.GetColumnName(),
						std::move(*values), column.IsNullable() });
					break;
				}
			}
		}
		return lists;
	}

}  // namespace DbSchema
