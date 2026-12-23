#pragma once

namespace TableHelpers {

// EV7 — what a public read of events or series does with the 18+ ones. An event
// is 18+ when its own flag or its series' says so. Pick the value with
// Events::AdultVisibilityFor (business_logic/events/event_visibility.h), never
// by hand. Every read defaults to kHide, so a caller that forgets is safe.
enum class AdultVisibility {
    kHide,     // left out
    kInclude,  // shown with the rest
    // One event or series opened by its link, behind the 18+ gate. A list
    // treats it as kHide: a gate covers one page, not a row among others.
    kGate,
};

// Whether a list shows its 18+ rows.
constexpr bool ListsAdult(AdultVisibility visibility) {
    return visibility == AdultVisibility::kInclude;
}

}  // namespace TableHelpers
