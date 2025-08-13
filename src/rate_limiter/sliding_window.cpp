#include "rate_limiter/sliding_window.hpp"
#include <chrono>
#include <stdexcept>

namespace ratelimiter {

SlidingWindow::SlidingWindow(const Config& config)
    : config_(config)
{
    if (config.max_requests == 0)
        throw std::invalid_argument("max_requests must be > 0");
    if (config.window_ms == 0)
        throw std::invalid_argument("window_ms must be > 0");
}

void SlidingWindow::evict_expired(const TimePoint& now) {
    auto cutoff = now - std::chrono::milliseconds(config_.window_ms);
    // O(k) amortised — each timestamp evicted at most once
    while (!timestamps_.empty() && timestamps_.front() <= cutoff) {
        timestamps_.pop_front();
    }
}

bool SlidingWindow::allow() {
    ++total_requests_;
    std::lock_guard<std::mutex> lock(mutex_);
    auto now = Clock::now();
    evict_expired(now);

    if (static_cast<uint32_t>(timestamps_.size()) < config_.max_requests) {
        timestamps_.push_back(now);
        return true;
    }

    ++denied_requests_;
    return false;
}

uint32_t SlidingWindow::current_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<uint32_t>(timestamps_.size());
}

uint32_t SlidingWindow::remaining() const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto sz = static_cast<uint32_t>(timestamps_.size());
    return (config_.max_requests > sz) ? (config_.max_requests - sz) : 0;
}

int64_t SlidingWindow::retry_after_ms() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (static_cast<uint32_t>(timestamps_.size()) < config_.max_requests)
        return 0;
    if (timestamps_.empty())
        return 0;

    auto now     = Clock::now();
    auto oldest  = timestamps_.front();
    auto expires = oldest + std::chrono::milliseconds(config_.window_ms);
    auto diff    = std::chrono::duration_cast<std::chrono::milliseconds>(expires - now).count();
    return (diff > 0) ? diff : 0;
}

void SlidingWindow::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    timestamps_.clear();
    total_requests_  = 0;
    denied_requests_ = 0;
}

} // namespace ratelimiter
