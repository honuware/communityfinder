#pragma once

#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// A guide page file: front matter between two `---` lines, then the body.
//
// The front matter is a small subset of YAML, read without a library:
//   key: value          plain, or in double quotes (\" and \\ inside them)
//   key: true           true or false, unquoted, is a yes or no
//   key: [a, b]         a list, each item plain or quoted; [] is an empty one
//   key:                the same list, one item to a line
//     - a
//   # a comment         a whole line
// Anything else (nesting, anchors, block text, single quotes) is a problem with
// its line, never a guess at what was meant.
namespace Registry {

using FrontMatterData = std::variant<std::string, bool, std::vector<std::string>>;

struct FrontMatterValue {
    FrontMatterData data;
    int line = 0;  // 1 is the file's first line
};

struct LineProblem {
    int line = 0;
    std::string message;
};

struct FrontMatter {
    std::map<std::string, FrontMatterValue> values;
    std::string body;   // line endings are LF; no blank lines at either end
    int bodyLine = 1;   // the file line the body starts on
    std::vector<LineProblem> problems;
};

// The text with CRLF turned to LF and a UTF-8 byte order mark taken off.
std::string NormalizeFileText(std::string_view text);

// Never throws: whatever is wrong is in `problems`, all of it.
FrontMatter ParseFrontMatter(std::string_view fileText);

}  // namespace Registry
