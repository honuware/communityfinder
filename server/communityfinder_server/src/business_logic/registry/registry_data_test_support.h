#pragma once

#include <string>
#include <string_view>
#include <vector>

// What each content phase's own test calls, so nothing on its list is lost
// without a word: every slug is entered in `kind` ("venues", "event_sources", …,
// or "pages") in the real data folder, or is in its left_out. Fails the running
// test once for each that is neither.
void ExpectEnteredOrLeftOut(std::string_view kind, const std::vector<std::string>& slugs);
