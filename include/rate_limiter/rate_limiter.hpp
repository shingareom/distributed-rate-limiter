#pragma once

#include "rate_limiter/token_bucket.hpp"
#include "rate_limiter/sliding_window.hpp"
#include <memory>
#include <string>
#include <variant>

namespace ratelimiter {

/// Algorithm selector
enum class Algorithm {
    TOKEN_BUCKET,
    SLIDING_WINDOW
};

/// Result of a rate-limit check
struct RateLimitResult {
    bool     allowed;
    uint64_t remaining;       ///< Remaining capacity in current window/bucket
    int64_t  retry_after_ms; ///< How long to wait before retrying (0 if allowed)
    std::string algorithm;
    std::string client_id;
};

/**
 * Unified Rate Limiter
 *
 * Wraps either a TokenBucket or a SlidingWindow behind a single interface.
 * Created per-client by PolicyManager.
 */
class RateLimiter {
public:
    /// Construct with a TokenBucket
    RateLimiter(const std::string& client_id,
                const TokenBucket::Config& cfg);

    /// Construct with a SlidingWindow
    RateLimiter(const std::string& client_id,
                const SlidingWindow::Config& cfg);

    /**
     * Check and record a request.
     * @return RateLimitResult with decision and metadata
     */
    RateLimitResult check_request();

    Algorithm   algo_type()  const { return algo_type_; }
    std::string algorithm()  const { return algorithm_; }
    std::string client_id()  const { return client_id_; }

    uint64_t total_requests() const;
    uint64_t denied_requests() const;
    uint64_t accepted_requests() const;

private:
    std::string algorithm_;   ///< human-readable name
    std::string client_id_;
    Algorithm   algo_type_;
    std::unique_ptr<TokenBucket>   token_bucket_;
    std::unique_ptr<SlidingWindow> sliding_window_;
};

} // namespace ratelimiter
