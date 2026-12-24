# The app endpoint registration table (web_app.cpp) — anchors the framework
# endpoints (via honuware's RegisterFrameworkEndpoints) plus the app's own
# endpoints: the Phase 9 account admin pair, the EV1 events surface, the EV2
# calendar (ICS) endpoints and the EV3 submission pipeline.
target_sources(communityfinder_core PRIVATE
    endpoint_registrations.h
    web_app.cpp
    admin_create_user.h
    admin_create_user.cpp
    admin_event_submission_settings.h
    admin_event_submission_settings.cpp
    admin_ingest_events.h
    admin_ingest_events.cpp
    admin_reset_password.h
    admin_reset_password.cpp
    admin_review_event.h
    admin_review_event.cpp
    admin_review_submission.h
    admin_review_submission.cpp
    event_submissions.h
    event_submissions.cpp
    events_json.h
    events_json.cpp
    get_event_detail.h
    get_event_detail.cpp
    get_event_ics.h
    get_event_ics.cpp
    get_event_series.h
    get_event_series.cpp
    get_events_ics_feed.h
    get_events_ics_feed.cpp
    get_upcoming_events.h
    get_upcoming_events.cpp
    register_app_services.h
    register_app_services.cpp
    review_request_body.h
    review_request_body.cpp
)

# Stream B — the guide's public read endpoints (GD2 §4): one TU per resource,
# its list and detail routes together, sharing guide_json.
target_sources(communityfinder_core PRIVATE
    guide_json.h
    guide_json.cpp
    get_guide_graveyard.h
    get_guide_graveyard.cpp
    get_guide_neighborhoods.h
    get_guide_neighborhoods.cpp
    get_guide_organizations.h
    get_guide_organizations.cpp
    get_guide_pages.h
    get_guide_pages.cpp
    get_guide_places.h
    get_guide_places.cpp
    get_guide_scenes.h
    get_guide_scenes.cpp
    get_guide_services.h
    get_guide_services.cpp
    get_guide_venues.h
    get_guide_venues.cpp
)

# EV4 — the app's scheduled-job endpoints communityfinder_helper POSTs to: one
# thin TU per job over business_logic/jobs, sharing honuware's
# scheduled_job_handler (the run_scheduled_jobs gate and the one transaction).
# The five cleanup/digest jobs are honuware's own endpoints (EV4 §9).
target_sources(communityfinder_core PRIVATE
    admin_archive_past_events.h
    admin_archive_past_events.cpp
    admin_expire_unreviewed_events.h
    admin_expire_unreviewed_events.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    jobs_endpoint_test_support.h
    jobs_endpoint_test_support.cpp
    admin_archive_past_events_test.cpp
    admin_expire_unreviewed_events_test.cpp
    scheduled_job_routes_test.cpp
)

# EV4 §10 — past events: the past-events list, the public settings the events
# pages read, and the admin settings beside the submission limits.
target_sources(communityfinder_core PRIVATE
    admin_past_event_settings.h
    admin_past_event_settings.cpp
    get_event_settings.h
    get_event_settings.cpp
    get_past_events.h
    get_past_events.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    admin_past_event_settings_test.cpp
    get_event_settings_test.cpp
    get_past_events_test.cpp
)

# EV7 — 18+ events: the site's switch, each member's own choice, and the quiet manage_events check both
# detail endpoints use for a curator's preview.
target_sources(communityfinder_core PRIVATE
    admin_adult_event_settings.h
    admin_adult_event_settings.cpp
    event_preferences.h
    event_preferences.cpp
    events_reviewer.h
    events_reviewer.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    admin_adult_event_settings_test.cpp
    event_preferences_test.cpp
)

# CM3 — event photos and video: the curator's gallery-row add (consent stamp
# and cap) and the cap's admin setting. The flyer route rides event_submissions.
target_sources(communityfinder_core PRIVATE
    admin_event_gallery_photos.h
    admin_event_gallery_photos.cpp
    admin_event_gallery_settings.h
    admin_event_gallery_settings.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    admin_event_gallery_photos_test.cpp
    admin_event_gallery_settings_test.cpp
)

# CM3 Phase 2 — the curator's event finder (§9).
target_sources(communityfinder_core PRIVATE
    admin_event_search.h
    admin_event_search.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    admin_event_search_test.cpp
)

# CM3 Phase 2 — photo-removal requests, the public form (§12.3).
target_sources(communityfinder_core PRIVATE
    photo_removal_requests.h
    photo_removal_requests.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    photo_removal_requests_test.cpp
)

# CM1 §4 — feedback loops: reports and tips (the public form and the member's
# own), claims, the curators' queue with its settings, and the queue's two
# scheduled jobs, sharing feedback_json.
target_sources(communityfinder_core PRIVATE
    feedback_json.h
    feedback_json.cpp
    listing_reports.h
    listing_reports.cpp
    listing_claims.h
    listing_claims.cpp
    admin_feedback.h
    admin_feedback.cpp
    admin_feedback_jobs.h
    admin_feedback_jobs.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    feedback_json_test.cpp
    listing_reports_test.cpp
    listing_claims_test.cpp
    admin_feedback_test.cpp
    admin_feedback_jobs_test.cpp
)

# AD1 — the curator editors' delete check: what still points at a record,
# counted with the server's reach.
target_sources(communityfinder_core PRIVATE
    get_record_references.h
    get_record_references.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    get_record_references_test.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    guide_endpoint_test_support.h
    guide_endpoint_test_support.cpp
    guide_json_test.cpp
    get_guide_graveyard_test.cpp
    get_guide_neighborhoods_test.cpp
    get_guide_organizations_test.cpp
    get_guide_pages_test.cpp
    get_guide_places_test.cpp
    get_guide_scenes_test.cpp
    get_guide_services_test.cpp
    get_guide_venues_test.cpp
)

# App-side HTTP tests for the framework account endpoints in CF's build (Phase 4).
# register is app-side (its PostRegisterHook seam) + the open-registration policy is
# CF-specific; login/verify/me/remember/set_user_info/update_user_password are
# covered by the honuware component suite composed against CF's schema. Plus the
# EV1 events endpoints (one test file per endpoint, sharing
# events_endpoint_test_support) and the photo seam.
target_sources(communityfinder_test_cases PUBLIC
    register_test.cpp
    crud_test.cpp
    roles_permissions_test.cpp
    admin_users_test.cpp
    events_endpoint_test_support.h
    events_endpoint_test_support.cpp
    admin_event_submission_settings_test.cpp
    admin_ingest_events_test.cpp
    admin_review_event_test.cpp
    admin_review_submission_test.cpp
    event_submissions_test.cpp
    events_json_test.cpp
    get_event_detail_test.cpp
    get_event_ics_test.cpp
    get_event_series_test.cpp
    get_events_ics_feed_test.cpp
    get_upcoming_events_test.cpp
    register_app_services_test.cpp
)

# AD1: CF's reviewed public routes for honuware's route census (honuware
# 6908d29), which runs in this executable over every route it serves.
target_sources(communityfinder_test_cases PUBLIC
    app_public_routes_test.cpp
    app_permission_matrix_test.cpp
)

# PL5 Phase 3: how the app's tables are merged when an admin merges two accounts,
# and what honuware brings that stays off here until somebody sets it up
# (payments, Google and Microsoft sign-in).
target_sources(communityfinder_core PRIVATE
    app_person_merge_rules.h
    app_person_merge_rules.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    app_person_merge_rules_test.cpp
    framework_defaults_test.cpp
)
