#include "business_logic/registry/content_text.h"

#include <algorithm>
#include <cstddef>
#include <optional>

namespace Registry {

namespace {

bool IsAlnum(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

bool IsHostCharacter(char c) {
    return IsAlnum(c) || c == '-' || c == '.';
}

// The target that starts at `at`: up to a space, an end quote or angle bracket,
// or the closing bracket that isn't one of its own.
std::string ReadTarget(std::string_view line, std::size_t at) {
    if (at < line.size() && line[at] == '<') {
        const std::size_t end = line.find('>', at);
        return std::string(line.substr(at + 1, end == std::string_view::npos ? end : end - at - 1));
    }
    int depth = 0;
    std::size_t end = at;
    for (; end < line.size(); ++end) {
        const char c = line[end];
        if (c == ' ' || c == '\t' || c == '"' || c == '<' || c == '>') break;
        if (c == '(') ++depth;
        if (c == ')' && depth-- == 0) break;
    }
    return std::string(line.substr(at, end - at));
}

// The [ that the ] at `close` ends, in the same paragraph.
std::optional<std::size_t> OpeningBracket(std::string_view text, std::size_t close) {
    int depth = 0;
    for (std::size_t at = close; at > 0;) {
        --at;
        if (text[at] == ']') ++depth;
        if (text[at] == '[' && depth-- == 0) return at;
        if (text[at] == '\n') {
            const std::size_t before = at == 0 ? std::string_view::npos
                                               : text.find_last_not_of(" \t\r", at - 1);
            if (before == std::string_view::npos || text[before] == '\n') return std::nullopt;
        }
    }
    return std::nullopt;
}

}  // namespace

std::vector<TextLink> FindLinks(std::string_view text) {
    std::vector<TextLink> links;
    // The words of each [text](target), which can run over lines. An address in
    // them is only what the reader sees: the link goes to its target.
    std::vector<bool> linkText(text.size(), false);
    for (std::size_t at = text.find("]("); at != std::string_view::npos; at = text.find("](", at + 2)) {
        if (const auto open = OpeningBracket(text, at)) {
            std::fill(linkText.begin() + static_cast<std::ptrdiff_t>(*open),
                      linkText.begin() + static_cast<std::ptrdiff_t>(at), true);
        }
    }
    int number = 0;
    std::size_t nextStart = 0;
    for (const std::string& whole : LinesOf(text)) {
        ++number;
        const std::size_t lineStart = nextStart;
        nextStart += whole.size() + 1;
        const std::string_view line = whole;
        const std::string lowered = Lowered(line);
        std::vector<bool> taken(line.size() + 1, false);
        auto add = [&](std::size_t at, bool image) {
            while (at < line.size() && line[at] == ' ') ++at;
            std::string target = ReadTarget(line, at);
            std::fill(taken.begin() + static_cast<std::ptrdiff_t>(std::min(at, line.size())),
                      taken.begin() + static_cast<std::ptrdiff_t>(
                          std::min(at + target.size() + 1, line.size())), true);
            links.push_back({ std::move(target), number, image });
        };

        for (std::size_t at = line.find("]("); at != std::string_view::npos;
             at = line.find("](", at + 2)) {
            // The bracket this one closes says whether it's an image.
            const auto open = OpeningBracket(text, lineStart + at);
            add(at + 2, open && *open > 0 && text[*open - 1] == '!');
        }
        // "[name]: target"
        const std::size_t start = line.find_first_not_of(' ');
        if (start != std::string_view::npos && line[start] == '[') {
            const std::size_t close = line.find("]:", start);
            if (close != std::string_view::npos) add(close + 2, false);
        }
        for (std::string_view attribute : { "href=", "src=" }) {
            for (std::size_t at = lowered.find(attribute); at != std::string::npos;
                 at = lowered.find(attribute, at + 1)) {
                std::size_t value = at + attribute.size();
                if (value < line.size() && (line[value] == '"' || line[value] == '\'')) ++value;
                add(value, attribute == "src=");
            }
        }
        for (std::string_view scheme : { "http://", "https://", "www." }) {
            for (std::size_t at = lowered.find(scheme); at != std::string::npos;
                 at = lowered.find(scheme, at + 1)) {
                if (taken[at] || linkText[lineStart + at]
                    || (at > 0 && (IsHostCharacter(line[at - 1]) || line[at - 1] == '/'))) {
                    continue;
                }
                std::string target = ReadTarget(line, at);
                // Punctuation that ends the sentence, not the address.
                while (!target.empty()
                       && std::string_view(".,;:!?*_'").find(target.back()) != std::string_view::npos) {
                    target.pop_back();
                }
                if (scheme == "www.") target = "http://" + target;
                links.push_back({ std::move(target), number, false });
            }
        }
    }
    return links;
}

std::string_view LinkPath(std::string_view target) {
    return target.substr(0, target.find_first_of("?#"));
}

bool IsHttpAddress(std::string_view text) {
    std::size_t at = 0;
    if (text.starts_with("https://")) at = 8;
    else if (text.starts_with("http://")) at = 7;
    else return false;
    if (std::any_of(text.begin(), text.end(), [](char c) {
            return static_cast<unsigned char>(c) <= ' ' || c == '"' || c == '<' || c == '>';
        })) {
        return false;
    }
    const std::string_view host = text.substr(at, text.find_first_of("/?#:", at) - at);
    return host.find('.') != std::string_view::npos && IsAlnum(host.front()) && IsAlnum(host.back())
        && host.find("..") == std::string_view::npos
        && std::all_of(host.begin(), host.end(), IsHostCharacter);
}

std::vector<std::string> LinesOf(std::string_view text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = text.find('\n', start);
        lines.emplace_back(text.substr(start, end == std::string_view::npos ? end : end - start));
        if (end == std::string_view::npos) return lines;
        start = end + 1;
    }
}

std::string Lowered(std::string_view text) {
    std::string lowered(text);
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    });
    return lowered;
}

std::size_t CharacterCount(std::string_view text) {
    return static_cast<std::size_t>(std::count_if(text.begin(), text.end(), [](char c) {
        return (static_cast<unsigned char>(c) & 0xC0) != 0x80;
    }));
}

bool HasEmailAddress(std::string_view text) {
    // Walked out from each @, so a long line can't make a regex recurse.
    for (std::size_t at = text.find('@'); at != std::string_view::npos; at = text.find('@', at + 1)) {
        const auto isLocal = [](char c) {
            return IsAlnum(c) || std::string_view("._%+-").find(c) != std::string_view::npos;
        };
        if (at == 0 || !isLocal(text[at - 1])) continue;
        std::size_t end = at + 1;
        while (end < text.size() && IsHostCharacter(text[end])) ++end;
        std::string_view host = text.substr(at + 1, end - at - 1);
        while (!host.empty() && !IsAlnum(host.back())) host.remove_suffix(1);
        if (!host.empty() && host.find('.', 1) != std::string_view::npos) return true;
    }
    return false;
}

bool MentionsDomain(std::string_view text, std::string_view domain, bool addressesOnly) {
    if (domain.empty()) return false;
    const std::string lowered = Lowered(text);
    const std::string wanted = Lowered(domain);
    for (std::size_t at = lowered.find(wanted); at != std::string::npos;
         at = lowered.find(wanted, at + 1)) {
        const std::size_t end = at + wanted.size();
        if (at > 0 && (IsAlnum(lowered[at - 1]) || lowered[at - 1] == '-')) continue;
        if (end < lowered.size() && (IsAlnum(lowered[end]) || lowered[end] == '-')) continue;
        if (end + 1 < lowered.size() && lowered[end] == '.' && IsAlnum(lowered[end + 1])) continue;
        if (!addressesOnly) return true;
        std::size_t host = at;
        while (host > 0 && IsHostCharacter(lowered[host - 1])) --host;
        if ((host >= 3 && lowered.compare(host - 3, 3, "://") == 0)
            || lowered.compare(host, 4, "www.") == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace Registry
