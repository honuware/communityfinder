#include "business_logic/registry/content_blocks.h"

#include <algorithm>
#include <optional>
#include <regex>
#include <utility>

#include "business_logic/registry/content_text.h"

namespace Registry {

namespace {

bool IsDigit(char c) {
    return c >= '0' && c <= '9';
}

// After PlainText, a byte past ASCII is part of a letter (é), never punctuation.
bool IsWordCharacter(char c) {
    return IsDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
        || static_cast<unsigned char>(c) >= 0x80;
}

// Punctuation outside ASCII as what it stands for, and symbols as a space. The
// characters are written as their bytes: curly quotes, two hyphens, two dashes.
std::string PlainCharacters(std::string_view text) {
    std::string plain;
    for (std::size_t at = 0; at < text.size();) {
        const auto lead = static_cast<unsigned char>(text[at]);
        const std::size_t length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
        const std::string_view character = text.substr(at, length);
        at += length;
        if (character == "\xE2\x80\x98" || character == "\xE2\x80\x99") plain += '\'';
        else if (character == "\xE2\x80\x9C" || character == "\xE2\x80\x9D") plain += '"';
        else if (character == "\xE2\x80\x90" || character == "\xE2\x80\x91") plain += '-';
        else if (character == "\xE2\x80\x93" || character == "\xE2\x80\x94") plain += " - ";
        // Latin-1 signs, general punctuation and symbols, and emoji.
        else if (lead == 0xC2 || lead == 0xE2 || lead >= 0xF0) plain += ' ';
        else plain += character;
    }
    return plain;
}

std::string ReplaceAll(std::string text, std::string_view from, std::string_view to) {
    for (std::size_t at = text.find(from); at != std::string::npos;
         at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

// The bracket that closes the one at `open`, or nothing.
std::optional<std::size_t> Closing(std::string_view text, std::size_t open, char opens, char closes) {
    int depth = 0;
    for (std::size_t at = open; at < text.size(); ++at) {
        if (text[at] == opens) ++depth;
        if (text[at] == closes && --depth == 0) return at;
    }
    return std::nullopt;
}

// [text](address) as text.
std::string WithoutAddresses(std::string_view text) {
    std::string kept;
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text[at] == '[') {
            const auto close = Closing(text, at, '[', ']');
            if (close && *close + 1 < text.size() && text[*close + 1] == '(') {
                if (const auto end = Closing(text, *close + 1, '(', ')')) {
                    kept += WithoutAddresses(text.substr(at + 1, *close - at - 1));
                    at = *end;
                    continue;
                }
            }
        }
        kept += text[at];
    }
    return kept;
}

bool Matches(std::string_view text, const std::regex& pattern) {
    return std::regex_search(text.begin(), text.end(), pattern);
}

bool HasYear(std::string_view text) {
    static const std::regex pattern(R"(\b(?:18|19|20)\d{2}s?\b)");
    for (std::regex_iterator<std::string_view::const_iterator> found(text.begin(), text.end(), pattern), end;
         found != end; ++found) {
        // $2000 is money.
        const auto at = static_cast<std::size_t>(found->position());
        if (at == 0 || text[at - 1] != '$') return true;
    }
    return false;
}

bool HasPhone(std::string_view text) {
    // Seven digits or ten, one from abroad (+44 ...), and one that ends in a word
    // (1-800-555-TALK).
    static const std::regex number(
        R"(\b\d{3}(?: - |[ .-])\d{4}\b|\b\d{6}(?: - |[ .-])\d{4}\b|\b\d{10}\b)"
        R"(|\+\d[\d .()-]{6,18}\d|\b\d{3}[.-][A-Z\d]{3}[ .-]?[A-Z\d]{4}\b)");
    // Any number a reader is told to call or text: "text HOME to 741741".
    static const std::regex told(
        R"(\b(?:call|text|dial|phone)(?:[^.!?]{0,40} (?:at|to|on))? \d{3,8}\b(?![,.]\d| ?%))",
        std::regex::ECMAScript | std::regex::icase);
    if (Matches(text, number) || Matches(text, told)) return true;
    // A help line's three digits, on their own: not in $988 or 1,988.
    static const std::regex helpLine(R"(\b(?:988|9-8-8|[2-9]11|[2-9]-1-1)\b(?![,.]\d| ?%))");
    for (std::regex_iterator<std::string_view::const_iterator> found(text.begin(), text.end(), helpLine), end;
         found != end; ++found) {
        const auto at = static_cast<std::size_t>(found->position());
        if (at == 0 || std::string_view("$,.").find(text[at - 1]) == std::string_view::npos) return true;
    }
    return false;
}

struct Marker {
    std::size_t indent = 0;
    std::size_t length = 0;  // up to the item's text
};

std::optional<Marker> ListMarker(std::string_view line) {
    const std::size_t indent = std::min(line.find_first_not_of(' '), line.size());
    std::size_t at = indent;
    if (at < line.size() && std::string_view("-*+").find(line[at]) != std::string_view::npos) {
        ++at;
    } else {
        while (at < line.size() && IsDigit(line[at])) ++at;
        if (at == indent || at == line.size() || (line[at] != '.' && line[at] != ')')) {
            return std::nullopt;
        }
        ++at;
    }
    if (at < line.size() && line[at] != ' ') return std::nullopt;
    return Marker{ indent, std::min(line.find_first_not_of(' ', at), line.size()) };
}

// A line of only ---, *** or ___, spaces allowed between.
bool IsBreak(std::string_view line) {
    char mark = 0;
    int count = 0;
    for (const char c : line) {
        if (c == ' ') continue;
        if ((c != '-' && c != '*' && c != '_') || (mark != 0 && c != mark)) return false;
        mark = c;
        ++count;
    }
    return count >= 3;
}

// The |---|---| under a table's heading row.
bool IsTableDivider(std::string_view line) {
    return line.find('|') != std::string_view::npos && line.find('-') != std::string_view::npos
        && line.find_first_not_of(" |:-") == std::string_view::npos;
}

std::optional<std::string> HeadingText(std::string_view line) {
    const std::size_t start = line.find_first_not_of(' ');
    if (start == std::string_view::npos || start > 3) return std::nullopt;
    const std::size_t end = std::min(line.find_first_not_of('#', start), line.size());
    if (end == start || end - start > 6 || (end < line.size() && line[end] != ' ')) {
        return std::nullopt;
    }
    std::string_view text = line.substr(end);
    // "## Text ##" closes with marks that aren't part of it.
    const std::size_t last = text.find_last_not_of("# ");
    if (last != std::string_view::npos && last + 1 < text.size() && text[last + 1] == ' ') {
        text = text.substr(0, last + 1);
    }
    return std::string(text);
}

class BlockReader {
public:
    std::vector<TextBlock> Read(std::string_view body) {
        std::vector<std::string> lines = LinesOf(ReplaceAll(std::string(body), "\t", "    "));
        for (std::string& line : lines) {
            // A quote's text is read like any other.
            for (std::size_t at = line.find_first_not_of(' ');
                 at != std::string::npos && at < 4 && line[at] == '>';
                 at = line.find_first_not_of(' ')) {
                line.erase(0, line.size() > at + 1 && line[at + 1] == ' ' ? at + 2 : at + 1);
            }
        }
        for (std::size_t i = 0; i < lines.size(); ++i) {
            number_ = static_cast<int>(i) + 1;
            Line(lines[i], i + 1 < lines.size() ? lines[i + 1] : std::string());
        }
        for (TextBlock& block : blocks_) block.text = PlainText(block.raw);
        return std::move(blocks_);
    }

private:
    struct OpenItem {
        std::size_t indent = 0;
        std::size_t block = 0;
    };

    void Line(const std::string& line, const std::string& next) {
        const std::size_t indent = line.find_first_not_of(' ');
        if (indent == std::string::npos) {
            open_ = false;
            table_.reset();
            return;
        }
        if (line.compare(indent, 3, "```") == 0 || line.compare(indent, 3, "~~~") == 0) {
            inCode_ = !inCode_;
            EndAll();
            return;
        }
        // Nothing in a code block is a heading or a list, but its facts count.
        if (inCode_) {
            Text(line);
            return;
        }
        if (IsBreak(line)) {
            EndAll();
            return;
        }
        if (std::optional<std::string> heading = HeadingText(line)) {
            EndAll();
            Add(BlockKind::kHeading, std::move(*heading));
            open_ = false;
            return;
        }
        if (table_) {
            if (IsTableDivider(line)) return;
            Add(BlockKind::kTableRow, line, { *table_ });
            open_ = false;
            return;
        }
        if (line.find('|') != std::string::npos && IsTableDivider(next)) {
            EndAll();
            Add(BlockKind::kTableRow, line);
            open_ = false;
            table_ = blocks_.size() - 1;
            return;
        }
        if (const std::optional<Marker> marker = ListMarker(line)) {
            Item(line, *marker);
            return;
        }
        // Text after a blank line that isn't under an item ends the list.
        if (!open_ && indent < 2) items_.clear();
        Text(line);
    }

    void Item(const std::string& line, const Marker& marker) {
        if (items_.empty()) {
            listIntro_.reset();
            if (!blocks_.empty()
                && (blocks_.back().kind == BlockKind::kParagraph
                    || blocks_.back().kind == BlockKind::kHeading)) {
                listIntro_ = blocks_.size() - 1;
            }
        }
        while (!items_.empty() && items_.back().indent >= marker.indent) items_.pop_back();
        Add(BlockKind::kListItem, line.substr(marker.length), ItemIntros());
        items_.push_back({ marker.indent, blocks_.size() - 1 });
    }

    std::vector<std::size_t> ItemIntros() const {
        std::vector<std::size_t> intros;
        if (listIntro_) intros.push_back(*listIntro_);
        for (const OpenItem& item : items_) intros.push_back(item.block);
        return intros;
    }

    // A line of a paragraph, or more of a list item.
    void Text(const std::string& line) {
        if (open_) {
            blocks_.back().raw += "\n" + line;
        } else if (items_.empty()) {
            Add(BlockKind::kParagraph, line);
        } else {
            Add(BlockKind::kListItem, line, ItemIntros());
        }
    }

    void Add(BlockKind kind, std::string raw, std::vector<std::size_t> introducedBy = {}) {
        blocks_.push_back({ kind, number_, std::move(raw), "", std::move(introducedBy) });
        open_ = true;
    }

    void EndAll() {
        open_ = false;
        table_.reset();
        items_.clear();
    }

    std::vector<TextBlock> blocks_;
    std::vector<OpenItem> items_;           // the list items the next line is under
    std::optional<std::size_t> listIntro_;  // what the current list follows
    std::optional<std::size_t> table_;      // the current table's heading row
    bool open_ = false;                     // the last block takes the next line
    bool inCode_ = false;
    int number_ = 0;
};

}  // namespace

std::vector<TextBlock> BlocksOf(std::string_view body) {
    return BlockReader().Read(body);
}

std::string PlainText(std::string_view markdown) {
    std::string text = ReplaceAll(std::string(markdown), "&nbsp;", " ");
    text = PlainCharacters(WithoutAddresses(ReplaceAll(std::move(text), "&amp;", "&")));
    std::string plain;
    for (std::size_t at = 0; at < text.size(); ++at) {
        const char c = text[at];
        const bool wordBefore = at > 0 && IsWordCharacter(text[at - 1]);
        const bool wordAfter = at + 1 < text.size() && IsWordCharacter(text[at + 1]);
        if (c == '*' || c == '`' || (c == '_' && !(wordBefore && wordAfter))) continue;
        // A backslash before punctuation only says to show it as it is.
        if (c == '\\' && at + 1 < text.size() && !wordAfter && text[at + 1] != ' ') continue;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            if (!plain.empty() && plain.back() != ' ') plain += ' ';
        } else {
            plain += c;
        }
    }
    while (!plain.empty() && plain.back() == ' ') plain.pop_back();
    return plain;
}

bool HasWords(std::string_view text, std::string_view phrase) {
    if (phrase.empty()) return false;
    const auto splitsNumber = [&](std::size_t mark) {
        return mark > 0 && mark + 1 < text.size() && IsDigit(text[mark - 1]) && IsDigit(text[mark + 1])
            && std::string_view(".,:").find(text[mark]) != std::string_view::npos;
    };
    for (std::size_t at = text.find(phrase); at != std::string_view::npos;
         at = text.find(phrase, at + 1)) {
        const std::size_t end = at + phrase.size();
        const bool startsInside = at > 0 && IsWordCharacter(phrase.front())
            && (IsWordCharacter(text[at - 1]) || splitsNumber(at - 1));
        const bool endsInside = end < text.size() && IsWordCharacter(phrase.back())
            && (IsWordCharacter(text[end]) || splitsNumber(end));
        if (!startsInside && !endsInside) return true;
    }
    return false;
}

int WordCount(std::string_view text) {
    int count = 0;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = std::min(text.find(' ', at), text.size());
        const std::string_view word = text.substr(at, end - at);
        if (word.find("://") == std::string_view::npos && !word.starts_with("www.")
            && std::any_of(word.begin(), word.end(), IsWordCharacter)) {
            ++count;
        }
        at = end + 1;
    }
    return count;
}

std::vector<std::string> ChangingFacts(std::string_view text) {
    constexpr auto kFlags = std::regex::ECMAScript | std::regex::icase;
    static const std::regex money(R"(\$ ?\d|\d ?(?:dollars|bucks)\b)", kFlags);
    static const std::regex percentage(R"(\d ?(?:%|percent\b))", kFlags);
    static const std::string hour =
        "(?:one|two|three|four|five|six|seven|eight|nine|ten|eleven|twelve)";
    static const std::regex time(
        R"(\b\d{1,2}(?::\d{2})? ?(?:am|pm|a\.m|p\.m|o'clock)\b|\b\d{1,2}:\d{2}\b)"
        R"(|\b(?:noon|midday|midnight|o'clock)\b)"
        R"(|\b)" + hour + R"((?:[ -](?:fifteen|thirty|forty-five))? (?:am|pm|a\.m|p\.m)\b)"
        R"(|\b(?:half|quarter)[ -](?:past|after|to|till) (?:\d{1,2}|)" + hour + R"()\b)", kFlags);
    std::vector<std::string> facts;
    if (Matches(text, money)) facts.emplace_back("a dollar amount");
    if (Matches(text, percentage)) facts.emplace_back("a percentage");
    if (Matches(text, time)) facts.emplace_back("a clock time");
    return facts;
}

std::vector<std::string> FactsToSupport(std::string_view text) {
    std::vector<std::string> facts = ChangingFacts(text);
    if (HasPhone(text)) facts.emplace_back("a phone number");
    if (HasYear(text)) facts.emplace_back("a year");
    return facts;
}

bool HasDate(std::string_view text) {
    static const std::regex pattern(
        R"(\b(?:january|february|march|april|may|june|july|august|september|october|november|december) (?:19|20)\d{2}\b)"
        R"(|(?:^|[^\d/])(?:0?[1-9]|1[0-2])/(?:(?:0?[1-9]|[12]\d|3[01])/)?(?:19|20)\d{2}(?![\d/]))",
        std::regex::ECMAScript | std::regex::icase);
    return Matches(text, pattern);
}

}  // namespace Registry
