#pragma once

#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

namespace Feedback {

// CM1 §3.1 — a rolling-window count per visitor plus a site-wide one, in
// memory, moved here from CM3's photo-removal helper so reports, tips and
// CM2's forms share it. A restart forgets it, which is fine for forms this
// rare. Only accepted sends are counted, so a refused form costs the visitor
// nothing.
//
// "Visitor" is whatever the caller keys on: the client IP for a signed-out
// form (never stored), or the account for a signed-in one.
class VisitorRateLimiter {
public:
    // For a limiter that never caps the whole site (signed-in reports: a flood
    // of anonymous spam must never lock members out, pin-down 6).
    static constexpr int64_t kNoSiteWideCap = std::numeric_limits<int64_t>::max();

    VisitorRateLimiter(int64_t maxPerVisitor, int64_t maxSiteWide, int64_t windowUs);

    // True, counting it, when `visitor` may send one more at `nowUs` under the
    // limits it was made with.
    bool TryAcquire(std::string_view visitor, int64_t nowUs);

    // The same, under these limits instead: the report limits are admin
    // settings, read on each check so a change applies at once.
    bool TryAcquire(
        std::string_view visitor, int64_t nowUs, int64_t maxPerVisitor, int64_t maxSiteWide);

    void Clear();

private:
    void Expire(int64_t nowUs);

    const int64_t maxPerVisitor_;
    const int64_t maxSiteWide_;
    const int64_t windowUs_;
    std::mutex mutex_;
    std::map<std::string, std::deque<int64_t>, std::less<>> byVisitor_;
    std::deque<int64_t> siteWide_;
};

inline constexpr int64_t kRateWindowUs = 60LL * 60LL * 1'000'000LL;

// The two the report endpoint uses (pin-down 6). Signed out: by client IP,
// with the site-wide cap. Signed in: by account, with none. Their limits come
// from the settings on each check, so the numbers they're made with are only
// the defaults. Tests Clear() them first.
VisitorRateLimiter& SharedSignedOutReportLimiter();
VisitorRateLimiter& SharedMemberReportLimiter();

}  // namespace Feedback
