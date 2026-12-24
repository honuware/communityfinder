#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// A Markdown body as the content rules see it: its paragraphs, list items, table
// rows and headings, each as the words a reader sees, and the facts in them that
// go out of date.
namespace Registry {

enum class BlockKind { kParagraph, kHeading, kListItem, kTableRow };

struct TextBlock {
    BlockKind kind = BlockKind::kParagraph;
    int line = 1;      // 1 is the body's first line
    std::string raw;   // as written, without a quote's > or a list item's marker
    std::string text;  // PlainText(raw)
    // What introduces it, as places in the list of blocks: for a list item, the
    // paragraph or heading right above its list and the items it's nested in; for
    // a table row, the table's heading row.
    std::vector<std::size_t> introducedBy;
};

std::vector<TextBlock> BlocksOf(std::string_view body);

// The words a reader sees, on one line: a link's text without its address, no
// emphasis or code marks, straight quotes, plain spaces and hyphens. Two texts
// that read the same are the same, however each was typed.
std::string PlainText(std::string_view markdown);

// Whether `text` has `phrase` as whole words: "$5" isn't in "$50" or "$5.50".
// Both are PlainText already; lower both to ignore case.
bool HasWords(std::string_view text, std::string_view phrase);

// The words in a PlainText, not counting web addresses.
int WordCount(std::string_view text);

// What a PlainText states that changes: "a dollar amount", "a percentage" or
// "a clock time". Each kind once.
std::vector<std::string> ChangingFacts(std::string_view text);

// Those, and "a phone number" and "a year": what needs a claim behind it.
std::vector<std::string> FactsToSupport(std::string_view text);

// Whether a PlainText has a date a reader can judge it by: "January 2027",
// 1/2027 or 1/15/2027.
bool HasDate(std::string_view text);

}  // namespace Registry
