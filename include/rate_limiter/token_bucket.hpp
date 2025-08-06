#pragma once

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>

namespace ratelimiter {

/**
 * Token Bucket Rate Limiting Algorithm
 *
 * Maintains a "bucket" of tokens that refills at a constant rate.
 * Each incoming request consumes one token. When the bucket is empty,
 * the request is rejected. Supports burst traffic up to max_tokens capacity.
 *
 * Time complexity: O(1) per consume() call
 * Thread-safe: mutex-protected state
 */
class TokenBucket {
public:
    struct Config {
        std::string client_id;
        double      max_tokens;    ///< Burst capacity (bucket size)
        double      refill_rate;   ///< Tokens refilled per second
    };

    explicit TokenBucket(const Config& config);

    /**
     * Try to consume `tokens` tokens.
     * Internally calls refill() first based on elapsed time.
     * @return true  → request allowed
     * @return false → rate-limited (bucket empty)
     */
    bool consume(double tokens = 1.0);

    /// Approximate current tokens (for stats / monitoring)
    double available_tokens() const;

    const Config& config() const { return config_; }

    /// Reset bucket to full capacity
    void reset();

    uint64_t total_requests() const { return total_requests_.load(std::memory_order_relaxed); }
    uint64_t denied_requests() const { return denied_requests_.load(std::memory_order_relaxed); }
    uint64_t accepted_requests() const { return total_requests() - denied_requests(); }

private:
    /// Refill tokens proportional to elapsed time since last refill
    void refill();

    Config                                   config_;
    mutable std::mutex                       mutex_;
    double                                   current_tokens_;
    std::chrono::steady_clock::time_point    last_refill_;
    std::atomic<uint64_t>                    total_requests_{0};
    std::atomic<uint64_t>                    denied_requests_{0};
};

} // namespace ratelimiter
