#pragma once

#include <chrono>
#include <deque>
#include <mutex>
#include <string>
#include <cstdint>

namespace ratelimiter {

/**
 * Sliding Window Log Rate Limiting Algorithm
 *
 * Maintains a log (deque) of request timestamps within a rolling time window.
 * On each allow() call, expired timestamps are evicted from the front of the
 * deque. If the count of remaining timestamps < max_requests, the request
 * is accepted and its timestamp appended.
 *
 * Advantages over fixed window: no boundary burst problem.
 * Time complexity: O(k) amortised, where k = expired entries evicted.
 * Space complexity: O(max_requests) — bounded by limit.
 * Thread-safe: mutex-protected deque.
 */
class SlidingWindow {
public:
    struct Config {
        std::string client_id;
        uint32_t    max_requests;    ///< Max requests allowed per window
        uint32_t    window_ms;       ///< Window size in milliseconds
    };

    explicit SlidingWindow(const Config& config);

    /**
     * Check and record whether a new request is permitted.
     * Evicts stale timestamps before checking.
     * @return true  → request allowed
     * @return false → rate-limited (window is full)
     */
    bool allow();

    /// Current request count within the active window
    uint32_t current_count() const;

    /// Remaining allowed requests in current window
    uint32_t remaining() const;

    /// Milliseconds until oldest request leaves the window (0 if window not full)
    int64_t retry_after_ms() const;

    const Config& config() const { return config_; }

    void reset();

    uint64_t total_requests() const { return total_requests_; }
    uint64_t denied_requests() const { return denied_requests_; }
    uint64_t accepted_requests() const { return total_requests_ - denied_requests_; }

private:
    using Clock     = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    /// Remove timestamps older than `now - window_ms`
    void evict_expired(const TimePoint& now);

    Config                          config_;
    mutable std::mutex              mutex_;
    std::deque<TimePoint>           timestamps_;   ///< Request log within window
    uint64_t                        total_requests_{0};
    uint64_t                        denied_requests_{0};
};

} // namespace ratelimiter
