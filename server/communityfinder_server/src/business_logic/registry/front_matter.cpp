#include "business_logic/registry/front_matter.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>

namespace Registry {

namespace {

constexpr std::string_view kFence = "---";

std::string_view Trim(std::string_view text) {
    const std::size_t first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

std::vector<std::string_view> SplitLines(std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = text.find('\n', start);
        lines.push_back(text.substr(start, end == std::string_view::npos ? end : end - start));
        if (end == std::string_view::npos) return lines;
        start = end + 1;
    }
}

bool IsKey(std::string_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    });
}

class Parser {
public:
    explicit Parser(FrontMatter& result) : result_(result) {}

    void Line(std::string_view line, int number) {
        const std::string_view text = Trim(line);
        if (text.empty() || text.front() == '#') return;
        if (line.find('\t') != std::string_view::npos) {
            return Problem(number, "has a tab; use spaces");
        }
        if (line.starts_with("  - ") || Trim(line) == "-" || line.starts_with("- ")) {
            return ListItem(line, number);
        }
        FinishList();
        if (line.front() == ' ') {
            return Problem(number, "is indented; a value can't hold other keys");
        }
        const std::size_t colon = line.find(':');
        if (colon == std::string_view::npos) {
            return Problem(number, "isn't \"key: value\"");
        }
        const std::string key(Trim(line.substr(0, colon)));
        if (!IsKey(key)) return Problem(number, "isn't \"key: value\"");
        if (result_.values.contains(key) || key == listKey_) {
            return Problem(number, "gives \"" + key + "\" a second time");
        }
        const std::string_view rest = line.substr(colon + 1);
        const std::string_view value = Trim(rest);
        if (value.empty()) {
            listKey_ = key;
            listLine_ = number;
            return;
        }
        if (rest.front() != ' ') {
            return Problem(number, "needs a space after \"" + key + ":\"");
        }
        Value(key, value, number);
    }

    // A key with nothing after it is a list, and must have an item.
    void FinishList() {
        if (listKey_.empty()) return;
        if (list_.empty() && !listProblem_) {
            Problem(listLine_, "gives \"" + listKey_ + "\" no value");
        } else {
            result_.values[listKey_] = { std::move(list_), listLine_ };
        }
        listKey_.clear();
        list_.clear();
        listProblem_ = false;
    }

private:
    void Problem(int line, std::string message) {
        result_.problems.push_back({ line, std::move(message) });
    }

    void ListItem(std::string_view line, int number) {
        if (listKey_.empty()) {
            return Problem(number, "is a list item with no \"key:\" line above it");
        }
        listProblem_ = true;  // Until the item has been read.
        if (!line.starts_with("  - ")) {
            return Problem(number, "isn't a list item; write two spaces, a hyphen, a space and the item");
        }
        const std::string_view item = Trim(line.substr(4));
        if (item.empty()) return Problem(number, "is an empty list item");
        std::optional<std::string> value = Scalar(item, number, /*inList=*/false);
        if (!value) return;
        listProblem_ = false;
        list_.push_back(std::move(*value));
    }

    void Value(const std::string& key, std::string_view value, int number) {
        if (value == "true" || value == "false") {
            result_.values[key] = { value == "true", number };
        } else if (value.front() == '[') {
            if (auto items = InlineList(value, number)) {
                result_.values[key] = { std::move(*items), number };
            }
        } else if (auto text = Scalar(value, number, /*inList=*/false)) {
            result_.values[key] = { std::move(*text), number };
        }
    }

    // "text" to its end quote; `at` ends up after it.
    std::optional<std::string> Quoted(std::string_view text, std::size_t& at, int number) {
        std::string value;
        for (++at; at < text.size(); ++at) {
            if (text[at] == '"') {
                ++at;
                return value;
            }
            if (text[at] == '\\') {
                ++at;
                if (at >= text.size() || (text[at] != '"' && text[at] != '\\')) {
                    Problem(number, "has a \\ that isn't \\\" or \\\\");
                    return std::nullopt;
                }
            }
            value += text[at];
        }
        Problem(number, "has no closing quote");
        return std::nullopt;
    }

    // One whole value.
    std::optional<std::string> Scalar(std::string_view text, int number, bool inList) {
        if (text.front() == '"') {
            std::size_t at = 0;
            std::optional<std::string> value = Quoted(text, at, number);
            if (value && at != text.size()) {
                Problem(number, "has something after the closing quote");
                return std::nullopt;
            }
            return value;
        }
        // What YAML would read as something other than plain text.
        if (std::string_view("[]{}&*!|>'%@`,?").find(text.front()) != std::string_view::npos
            || text.starts_with("- ") || text == "-") {
            Problem(number, std::string("has a value starting with ") + text.front()
                                + "; put it in double quotes");
            return std::nullopt;
        }
        if (text.find(": ") != std::string_view::npos || text.back() == ':'
            || text.find(" #") != std::string_view::npos
            || (inList && text.find_first_of("[]{}\"") != std::string_view::npos)) {
            Problem(number, "has a value with \": \", \" #\", a bracket or a quote in it; "
                            "put it in double quotes");
            return std::nullopt;
        }
        return std::string(text);
    }

    std::optional<std::vector<std::string>> InlineList(std::string_view text, int number) {
        std::vector<std::string> items;
        std::size_t at = 1;
        auto skipSpaces = [&] { while (at < text.size() && text[at] == ' ') ++at; };
        skipSpaces();
        if (text.substr(at) == "]") return items;
        while (true) {
            skipSpaces();
            if (at < text.size() && text[at] == '"') {
                std::optional<std::string> item = Quoted(text, at, number);
                if (!item) return std::nullopt;
                items.push_back(std::move(*item));
            } else {
                const std::size_t end = std::min(text.find_first_of(",]", at), text.size());
                const std::string_view plain = Trim(text.substr(at, end - at));
                if (plain.empty()) {
                    Problem(number, "has an empty item in its list, or no closing ]");
                    return std::nullopt;
                }
                std::optional<std::string> item = Scalar(plain, number, /*inList=*/true);
                if (!item) return std::nullopt;
                items.push_back(std::move(*item));
                at = end;
            }
            skipSpaces();
            if (at < text.size() && text[at] == ',') {
                ++at;
                continue;
            }
            if (text.substr(std::min(at, text.size())) == "]") return items;
            Problem(number, "has a list that doesn't end with ]");
            return std::nullopt;
        }
    }

    FrontMatter& result_;
    std::string listKey_;
    int listLine_ = 0;
    std::vector<std::string> list_;
    bool listProblem_ = false;
};

}  // namespace

std::string NormalizeFileText(std::string_view text) {
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    std::string normalized;
    normalized.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
        normalized += text[i];
    }
    return normalized;
}

FrontMatter ParseFrontMatter(std::string_view fileText) {
    FrontMatter result;
    const std::string text = NormalizeFileText(fileText);
    const std::vector<std::string_view> lines = SplitLines(text);
    if (lines.front() != kFence) {
        result.problems.push_back({ 1, "must be ---, the start of the front matter" });
        return result;
    }

    Parser parser(result);
    std::size_t at = 1;
    while (at < lines.size() && lines[at] != kFence) {
        parser.Line(lines[at], static_cast<int>(at) + 1);
        ++at;
    }
    parser.FinishList();
    if (at == lines.size()) {
        result.problems.push_back({ 1, "opens front matter that no second --- line closes" });
        return result;
    }

    std::size_t first = at + 1;
    std::size_t last = lines.size();
    while (first < last && Trim(lines[first]).empty()) ++first;
    while (last > first && Trim(lines[last - 1]).empty()) --last;
    result.bodyLine = static_cast<int>(first) + 1;
    for (std::size_t i = first; i < last; ++i) {
        if (i != first) result.body += '\n';
        result.body += lines[i];
    }
    return result;
}

}  // namespace Registry
