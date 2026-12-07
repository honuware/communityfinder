# CM1 — feedback loops: reports, tips, claims and the curators' queue. The
# shared target list and rate limiter here are CM2's too.
target_sources(communityfinder_core PRIVATE
    claim_helper.h
    claim_helper.cpp
    feedback_mail.h
    feedback_mail.cpp
    feedback_notifications.h
    feedback_notifications.cpp
    feedback_queue_helper.h
    feedback_queue_helper.cpp
    feedback_result.h
    feedback_settings.h
    feedback_settings.cpp
    feedback_text.h
    feedback_text.cpp
    listing_target.h
    listing_target.cpp
    report_helper.h
    report_helper.cpp
    visitor_rate_limiter.h
    visitor_rate_limiter.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    claim_helper_test.cpp
    feedback_notifications_test.cpp
    feedback_queue_helper_test.cpp
    feedback_settings_test.cpp
    feedback_test_support.h
    feedback_test_support.cpp
    feedback_text_test.cpp
    listing_target_test.cpp
    report_helper_test.cpp
    visitor_rate_limiter_test.cpp
)
