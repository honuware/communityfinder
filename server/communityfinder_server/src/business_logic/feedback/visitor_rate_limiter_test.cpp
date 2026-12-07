#include "business_logic/feedback/visitor_rate_limiter.h"

#include <string>

#include <gtest/gtest.h>

// CM1 §3.1 — the limiter moved out of photo removal. CM3's own tests still
// cover it through PhotoRemovalRateLimiter; these cover what CM1 added.
namespace Feedback {
namespace {

constexpr int64_t kHour = kRateWindowUs;

TEST(VisitorRateLimiterTest, EachVisitorAndTheSiteHaveTheirOwnLimit) {
    VisitorRateLimiter limiter(2, 3, kHour);
    EXPECT_TRUE(limiter.TryAcquire("a", 0));
    EXPECT_TRUE(limiter.TryAcquire("a", 1));
    EXPECT_FALSE(limiter.TryAcquire("a", 2));  // a's two are used
    EXPECT_TRUE(limiter.TryAcquire("b", 3));
    EXPECT_FALSE(limiter.TryAcquire("c", 4));  // the site's three are used
}

TEST(VisitorRateLimiterTest, ASendCountsForExactlyOneWindow) {
    VisitorRateLimiter limiter(1, 10, kHour);
    EXPECT_TRUE(limiter.TryAcquire("a", 1000));
    EXPECT_FALSE(limiter.TryAcquire("a", 1000 + kHour - 1));
    EXPECT_TRUE(limiter.TryAcquire("a", 1000 + kHour));
}

// The report limits are settings, read on each check: a lower limit applies
// at once to what's already counted, a higher one frees the visitor.
TEST(VisitorRateLimiterTest, LimitsGivenPerCheckApplyAtOnce) {
    VisitorRateLimiter limiter(5, 60, kHour);
    EXPECT_TRUE(limiter.TryAcquire("a", 0, 5, 60));
    EXPECT_TRUE(limiter.TryAcquire("a", 1, 5, 60));
    EXPECT_FALSE(limiter.TryAcquire("a", 2, 2, 60));
    EXPECT_TRUE(limiter.TryAcquire("a", 3, 3, 60));
    EXPECT_FALSE(limiter.TryAcquire("b", 4, 5, 3));
}

TEST(VisitorRateLimiterTest, NoSiteWideCapMeansOnlyThePerVisitorLimit) {
    VisitorRateLimiter limiter(1, VisitorRateLimiter::kNoSiteWideCap, kHour);
    for (int person = 0; person < 500; ++person) {
        EXPECT_TRUE(limiter.TryAcquire("person-" + std::to_string(person), person)) << person;
    }
    EXPECT_FALSE(limiter.TryAcquire("person-7", 600));
}

// Pin-down 6: a flood of signed-out reports fills the site-wide cap, and a
// signed-in member can still send, because their limiter is a different one.
TEST(VisitorRateLimiterTest, AFullSignedOutCapLeavesMembersFree) {
    VisitorRateLimiter& signedOut = SharedSignedOutReportLimiter();
    VisitorRateLimiter& members = SharedMemberReportLimiter();
    signedOut.Clear();
    members.Clear();
    for (int visitor = 0; visitor < 60; ++visitor) {
        ASSERT_TRUE(signedOut.TryAcquire("10.0.0." + std::to_string(visitor), visitor, 5, 60));
    }
    EXPECT_FALSE(signedOut.TryAcquire("10.0.1.1", 100, 5, 60));
    EXPECT_TRUE(members.TryAcquire("person:42", 100, 20, VisitorRateLimiter::kNoSiteWideCap));
    signedOut.Clear();
    members.Clear();
}

TEST(VisitorRateLimiterTest, ClearForgetsEveryone) {
    VisitorRateLimiter limiter(1, 1, kHour);
    EXPECT_TRUE(limiter.TryAcquire("a", 0));
    EXPECT_FALSE(limiter.TryAcquire("b", 1));
    limiter.Clear();
    EXPECT_TRUE(limiter.TryAcquire("b", 2));
}

}  // namespace
}  // namespace Feedback
