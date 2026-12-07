#include "business_logic/feedback/feedback_text.h"

#include <cctype>

#include "business_logic/events/submission_email.h"
#include "util/types.h"

namespace Feedback {

std::string EscapeHtml(std::string_view text) {
    return Events::EscapeHtml(text);
}

bool IsSitePath(std::string_view path) {
    if (path.size() < 2 || path[0] != '/' || path[1] == '/') return false;
    for (char c : path) {
        const bool allowed = std::isalnum(static_cast<unsigned char>(c)) || c == '/' ||
                             c == '-' || c == '_' || c == '.' || c == '~' || c == '%';
        if (!allowed) return false;
    }
    return true;
}

bool LooksLikeEmail(std::string_view email) {
    const size_t at = email.find('@');
    if (at == std::string_view::npos || at == 0 || email.find('@', at + 1) != std::string_view::npos) {
        return false;
    }
    const std::string_view domain = email.substr(at + 1);
    if (domain.size() < 3 || domain.front() == '.' || domain.back() == '.' ||
        domain.find('.') == std::string_view::npos || domain.find("..") != std::string_view::npos) {
        return false;
    }
    for (char c : email) {
        if (std::isspace(static_cast<unsigned char>(c)) || std::iscntrl(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    return true;
}

std::string EscapeLines(std::string_view text) {
    std::string escaped;
    for (char c : EscapeHtml(text)) {
        if (c == '\r') continue;
        if (c == '\n') {
            escaped += "<br>\n";
        } else {
            escaped += c;
        }
    }
    return escaped;
}

std::string OneLine(std::string_view text) {
    std::string line(text);
    for (char& c : line) {
        if (std::iscntrl(static_cast<unsigned char>(c))) c = ' ';
    }
    return line;
}

std::string Lower(std::string_view text) {
    std::string lowered(text);
    for (char& c : lowered) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return lowered;
}

size_t CharacterCount(std::string_view text) {
    size_t count = 0;
    for (char c : text) {
        // Count every byte that doesn't continue a multi-byte sequence.
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) ++count;
    }
    return count;
}

}  // namespace Feedback
