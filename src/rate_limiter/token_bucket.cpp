#include "rate_limiter/token_bucket.hpp"
#include <algorithm>
#include <stdexcept>

namespace ratelimiter {

TokenBucket::TokenBucket(const Config& config)
    : config_(config)
    , current_tokens_(config.max_tokens)
    , last_refill_(std::chrono::steady_clock::now())
{
    if (config.max_tokens <= 0.0)
        throw std::invalid_argument("max_tokens must be > 0");
    if (config.refill_rate <= 0.0)
        throw std::invalid_argument("refill_rate must be > 0");
}

void TokenBucket::refill() {
    auto now     = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration<double>(now - last_refill_).count();
    last_refill_ = now;

    double new_tokens = elapsed * config_.refill_rate;
    current_tokens_   = std::min(current_tokens_ + new_tokens, config_.max_tokens);
}

bool TokenBucket::consume(double tokens) {
    total_requests_.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(mutex_);
    refill();

    if (current_tokens_ >= tokens) {
        current_tokens_ -= tokens;
        return true;
    }

    denied_requests_.fetch_add(1, std::memory_order_relaxed);
    return false;
}

double TokenBucket::available_tokens() const {
    std::lock_guard<std::mutex> lock(mutex_);
    // Peek at current tokens without side-effects
    auto  now     = std::chrono::steady_clock::now();
    auto  elapsed = std::chrono::duration<double>(now - last_refill_).count();
    return std::min(current_tokens_ + elapsed * config_.refill_rate, config_.max_tokens);
}

void TokenBucket::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    current_tokens_ = config_.max_tokens;
    last_refill_    = std::chrono::steady_clock::now();
    total_requests_.store(0, std::memory_order_relaxed);
    denied_requests_.store(0, std::memory_order_relaxed);
}

} // namespace ratelimiter
