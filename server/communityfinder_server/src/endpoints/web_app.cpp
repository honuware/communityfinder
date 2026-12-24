// The app endpoint registration table. It anchors the honuware framework endpoints
// (via RegisterFrameworkEndpoints) and — as they are added — the app's own
// endpoints, so a static-library object is never dead-stripped and its
// self-registering RoutingBase runs. This TU is itself anchored into the final link
// by Endpoints::RegisterAllEndpoints(), which every WebApp host (main.cpp, the test
// main) calls before RoutingBase::AddRoutes().
#include "endpoint_registrations.h"

// honuware's framework endpoints (login, register, verify, account, photo, generic
// CRUD, health, site_info, ...). Its RegisterFrameworkEndpoints() anchors them.
#include "endpoints/register_framework_endpoints.h"

// Include each APP endpoint header here as it is added (Phase 4 account surface,
// Phase 10 events), and add its `anchor = ...` line in RegisterAllEndpoints below.
#include "admin_create_user.h"
#include "admin_event_submission_settings.h"
#include "admin_ingest_events.h"
#include "admin_reset_password.h"
#include "admin_review_event.h"
#include "admin_review_submission.h"
#include "event_submissions.h"
#include "get_event_detail.h"
#include "get_event_ics.h"
#include "get_event_series.h"
#include "get_events_ics_feed.h"
#include "get_upcoming_events.h"

// Stream B — the guide (GD2 §4).
#include "get_guide_graveyard.h"
#include "get_guide_neighborhoods.h"
#include "get_guide_organizations.h"
#include "get_guide_pages.h"
#include "get_guide_places.h"
#include "get_guide_scenes.h"
#include "get_guide_services.h"
#include "get_guide_venues.h"

// EV4 — the app's scheduled jobs (POSTed by communityfinder_helper). The
// cleanups and the admin-alerts digest are honuware's, anchored there.
#include "admin_adult_event_settings.h"
#include "event_preferences.h"
#include "admin_archive_past_events.h"
#include "admin_expire_unreviewed_events.h"

// EV4 §10 — past events: the list, its settings, and the admin side.
#include "admin_past_event_settings.h"
#include "get_event_settings.h"
#include "get_past_events.h"

// CM3 — event photos and video: the gallery-row add and the cap's setting.
#include "admin_event_gallery_photos.h"
#include "admin_event_gallery_settings.h"

// CM3 Phase 2 — the curator's event finder.
#include "admin_event_search.h"
#include "photo_removal_requests.h"

// CM1 — feedback loops: reports and tips, claims, the curators' queue and its
// two scheduled jobs.
#include "admin_feedback.h"
#include "admin_feedback_jobs.h"
#include "listing_claims.h"
#include "listing_reports.h"

// AD1 — the curator editors' delete check: what still points at a record.
#include "get_record_references.h"

namespace Endpoints {

// Anchor every endpoint's translation unit into the final link.
//
// Each endpoint .cpp registers its route through a file-scope, self-registering
// RoutingBase object living in a STATIC library (communityfinder_core). A static
// archive only yields an object when the linker needs it to resolve an undefined
// symbol, so without a genuine reference the object is never extracted, the route
// is never registered, and the endpoint silently 404s at runtime.
//
// THE VOLATILE STORE IS LOAD-BEARING. Taking each address into an unused
// anonymous-namespace variable works at -O0 but NOT at -O2 — the optimiser deletes
// the unused internal-linkage variable, the relocation disappears, the linker never
// extracts the object, and EVERY app route 404s in a RELEASE build. A store through
// a volatile object is an observable side effect the compiler may not elide, so each
// address-of survives optimisation as a real relocation. (Casting between function
// pointer types is well-defined; these are only ever stored, never called through.)
//
// To add an app endpoint: add its include above and one `anchor = ...` line below.
void RegisterAllEndpoints() {
    // Framework endpoints are anchored by honuware.
    RegisterFrameworkEndpoints();

    // App endpoints — anchor each TU so its self-registering RoutingBase runs
    // (see the header comment: a static-archive object is dropped without a real
    // reference, and the route silently 404s — worse at -O2).
    using AnchorFunc = void (*)();
    static AnchorFunc volatile anchor = nullptr;
    (void)anchor;
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostAdminCreateUser);
    // Both settings routes (GET and PUT) ride this one anchor.
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetAdminEventSubmissionSettings);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostAdminIngestEvents);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostAdminResetPassword);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostAdminReviewEvent);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostAdminReviewSubmission);
    // All three submitter routes (submit, mine, withdraw) ride this one anchor.
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostEventSubmission);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetEventDetail);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetEventICal);
    // One anchor pulls in the whole TU, so both series routes register.
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetEventSeriesList);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetEventsICalFeed);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetUpcomingEvents);

    // Stream B — the guide. One anchor per TU; a TU's other route rides along.
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetGuideGraveyard);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetGuideNeighborhoods);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetGuideOrganizations);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetGuidePage);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetGuidePlaces);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetGuideScenes);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetGuideServices);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetGuideVenues);

    // EV4 — the app's scheduled jobs. A missing anchor here 404s the job in
    // Release only, and the helper just logs the failure every interval.
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostAdminArchivePastEvents);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostAdminExpireUnreviewedEvents);

    // EV4 §10 — past events. Both admin settings routes ride one anchor.
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetAdminPastEventSettings);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetEventSettings);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetPastEvents);

    // EV7 — the 18+ switch's two admin routes.
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetAdminAdultEventSettings);
    // And each member's own choice, GET and PUT.
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetEventPreferences);

    // CM3 — the gallery-row add, and the cap's two admin routes on one anchor.
    // The flyer route rides PostEventSubmission's.
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostAdminEventGalleryPhoto);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetAdminEventGallerySettings);

    // CM3 Phase 2 — the curator's event finder (§9).
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetAdminEventSearch);

    // CM3 Phase 2 — photo-removal requests, the public form (§12.3).
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostPhotoRemovalRequest);

    // CM1 — feedback loops. One anchor per TU; each TU's other routes ride
    // along (reports: six routes; claims: four; the queue: ten; the jobs: two).
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostListingReport);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostListingClaim);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetAdminFeedbackReports);
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::PostAdminNotifyFeedbackQueue);

    // AD1 — the curator editors' delete check.
    anchor = reinterpret_cast<AnchorFunc>(&Endpoints::GetRecordReferences);
}

}  // namespace Endpoints
