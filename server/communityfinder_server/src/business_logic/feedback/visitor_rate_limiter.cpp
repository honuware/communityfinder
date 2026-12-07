#include "business_logic/feedback/visitor_rate_limiter.h"

#include <iterator>

#include "business_logic/feedback/feedback_settings.h"

namespace Feedback {

VisitorRateLimiter::VisitorRateLimiter(int64_t maxPerVisitor, int64_t maxSiteWide, int64_t windowUs)
    : maxPerVisitor_(maxPerVisitor), maxSiteWide_(maxSiteWide), windowUs_(windowUs) {}

void VisitorRateLimiter::Expire(int64_t nowUs) {
    // A send counts until a full window has passed since it.
    const int64_t cutoff = nowUs - windowUs_;
    while (!siteWide_.empty() && siteWide_.front() <= cutoff) {
        siteWide_.pop_front();
    }
    for (auto it = byVisitor_.begin(); it != byVisitor_.end();) {
        std::deque<int64_t>& times = it->second;
        while (!times.empty() && times.front() <= cutoff) {
            times.pop_front();
        }
        it = times.empty() ? byVisitor_.erase(it) : std::next(it);
    }
}

bool VisitorRateLimiter::TryAcquire(std::string_view visitor, int64_t nowUs) {
    return TryAcquire(visitor, nowUs, maxPerVisitor_, maxSiteWide_);
}

bool VisitorRateLimiter::TryAcquire(
    std::string_view visitor, int64_t nowUs, int64_t maxPerVisitor, int64_t maxSiteWide) {
    std::lock_guard<std::mutex> lock(mutex_);
    Expire(nowUs);
    auto it = byVisitor_.find(visitor);
    const int64_t visitorCount = it == byVisitor_.end() ? 0 : static_cast<int64_t>(it->second.size());
    if (visitorCount >= maxPerVisitor || static_cast<int64_t>(siteWide_.size()) >= maxSiteWide) {
        return false;
    }
    byVisitor_[std::string(visitor)].push_back(nowUs);
    // Kept even without a cap, so the count is right if one is set later.
    siteWide_.push_back(nowUs);
    return true;
}

void VisitorRateLimiter::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    byVisitor_.clear();
    siteWide_.clear();
}

VisitorRateLimiter& SharedSignedOutReportLimiter() {
    static VisitorRateLimiter limiter(
        kFeedbackSignedOutVisitorHourlyRange.defaultValue,
        kFeedbackSignedOutSiteHourlyRange.defaultValue, kRateWindowUs);
    return limiter;
}

VisitorRateLimiter& SharedMemberReportLimiter() {
    static VisitorRateLimiter limiter(
        kFeedbackMemberHourlyRange.defaultValue, VisitorRateLimiter::kNoSiteWideCap, kRateWindowUs);
    return limiter;
}

}  // namespace Feedback
