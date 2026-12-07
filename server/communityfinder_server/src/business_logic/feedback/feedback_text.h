#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace Feedback {

// The small text checks and escapes the public forms share: CM3's photo
// removal, CM1's reports, tips and claims, and CM2's forms. Moved out of the
// photo-removal helper (CM1 §3.1).

// "/events/12" or "/events/series/t4t%20night": site-relative, never "//host",
// and only characters a path of ours uses.
bool IsSitePath(std::string_view path);

// Plain enough to catch a typo, not a full RFC 5322 parse: one @, something on
// each side, a dot in the domain, and no spaces.
bool LooksLikeEmail(std::string_view email);

// HTML-escaped, braces too, so FormatString never reads typed text as one of
// its placeholders (EV1's Events::EscapeHtml).
std::string EscapeHtml(std::string_view text);

// HTML-escaped, with each line break kept as <br>.
std::string EscapeLines(std::string_view text);

// A subject is one line: any control character becomes a space.
std::string OneLine(std::string_view text);

// Lower-cased (ASCII), for comparing addresses.
std::string Lower(std::string_view text);

// The length a person sees: UTF-8 code points, not bytes, as the database's
// char_length counts them.
size_t CharacterCount(std::string_view text);

}  // namespace Feedback
