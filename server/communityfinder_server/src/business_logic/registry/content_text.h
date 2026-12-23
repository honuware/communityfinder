#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// Reading the Markdown a page body or a description is written in, as far as the
// checkers need: its lines, and where its links go.
namespace Registry {

struct TextLink {
    std::string target;  // as written: "/guide/venues/pony?x=1", "https://…"
    int line = 1;        // 1 is the text's first line
    bool image = false;  // ![…](…)
};

// Every link: [text](target), [text][name]'s "[name]: target" line, <address>,
// href="target", and an address on its own. An address in a link's text isn't one.
std::vector<TextLink> FindLinks(std::string_view text);

// The target without its ?query and #fragment.
std::string_view LinkPath(std::string_view target);

bool IsHttpAddress(std::string_view text);

std::vector<std::string> LinesOf(std::string_view text);

std::string Lowered(std::string_view text);

// The number of characters, not bytes, of UTF-8 text.
std::size_t CharacterCount(std::string_view text);

bool HasEmailAddress(std::string_view text);

// Whether the text has the domain, or one under it. With `addressesOnly`, only as
// an address (after :// or as www.…): a note may say what a domain is.
bool MentionsDomain(std::string_view text, std::string_view domain, bool addressesOnly);

}  // namespace Registry
