#include "rate_limiter/rate_limiter.hpp"
#include <stdexcept>

namespace ratelimiter {

RateLimiter::RateLimiter(const std::string& client_id,
                          const TokenBucket::Config& cfg)
    : algorithm_("token_bucket")
    , client_id_(client_id)
    , algo_type_(Algorithm::TOKEN_BUCKET)
    , token_bucket_(std::make_unique<TokenBucket>(cfg))
{}

RateLimiter::RateLimiter(const std::string& client_id,
                          const SlidingWindow::Config& cfg)
    : algorithm_("sliding_window")
    , client_id_(client_id)
    , algo_type_(Algorithm::SLIDING_WINDOW)
    , sliding_window_(std::make_unique<SlidingWindow>(cfg))
{}

RateLimitResult RateLimiter::check_request() {
    RateLimitResult result;
    result.client_id  = client_id_;
    result.algorithm  = algorithm_;

    if (algo_type_ == Algorithm::TOKEN_BUCKET) {
        result.allowed         = token_bucket_->consume();
        double avail           = token_bucket_->available_tokens();
        result.remaining       = static_cast<uint64_t>(avail);
        result.retry_after_ms  = result.allowed ? 0 : 100; // rough estimate
    } else {
        result.allowed         = sliding_window_->allow();
        result.remaining       = sliding_window_->remaining();
        result.retry_after_ms  = result.allowed ? 0 : sliding_window_->retry_after_ms();
    }

    return result;
}

uint64_t RateLimiter::total_requests() const {
    if (algo_type_ == Algorithm::TOKEN_BUCKET)
        return token_bucket_->total_requests();
    return sliding_window_->total_requests();
}

uint64_t RateLimiter::denied_requests() const {
    if (algo_type_ == Algorithm::TOKEN_BUCKET)
        return token_bucket_->denied_requests();
    return sliding_window_->denied_requests();
}

uint64_t RateLimiter::accepted_requests() const {
    return total_requests() - denied_requests();
}

} // namespace ratelimiter
