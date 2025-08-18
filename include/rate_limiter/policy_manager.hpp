#pragma once

#include "rate_limiter/rate_limiter.hpp"
#include <memory>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <optional>
#include <vector>

namespace ratelimiter {

/**
 * Per-client policy configuration (stored in registry).
 */
struct ClientPolicy {
    std::string client_id;
    Algorithm   algorithm;

    // Token Bucket parameters
    double   max_tokens   = 100.0;
    double   refill_rate  = 10.0;   // tokens/sec

    // Sliding Window parameters
    uint32_t max_requests = 100;
    uint32_t window_ms    = 1000;

    // Metadata
    std::string description;
    bool        enabled = true;
};

/**
 * Policy Manager
 *
 * Maintains an unordered_map<client_id → RateLimiter> registry.
 * Thread-safe reads via shared_mutex (multiple concurrent readers,
 * exclusive writers).
 *
 * Supports CRUD for per-client policies and delegates check_request()
 * to the appropriate RateLimiter instance.
 */
class PolicyManager {
public:
    PolicyManager() = default;

    /**
     * Add or overwrite a client policy.
     * Creates a new RateLimiter for the client.
     * @return true if new policy, false if overwrite
     */
    bool upsert_policy(const ClientPolicy& policy);

    /**
     * Remove a client's policy.
     * @return true if removed, false if not found
     */
    bool remove_policy(const std::string& client_id);

    /**
     * Get the policy config for a client.
     */
    std::optional<ClientPolicy> get_policy(const std::string& client_id) const;

    /**
     * List all registered client IDs.
     */
    std::vector<std::string> list_clients() const;

    /**
     * Check a request for a given client.
     * If no policy is registered, a default lenient policy is applied.
     * @return RateLimitResult
     */
    RateLimitResult check_request(const std::string& client_id);

    /**
     * Get aggregate statistics across all clients.
     */
    struct GlobalStats {
        uint64_t total_clients;
        uint64_t total_requests;
        uint64_t total_accepted;
        uint64_t total_denied;
        double   overall_accept_rate; // 0.0–1.0
    };
    GlobalStats global_stats() const;

private:
    RateLimiter make_limiter(const ClientPolicy& policy) const;

    mutable std::shared_mutex                               rw_mutex_;
    std::unordered_map<std::string, ClientPolicy>           policies_;
    std::unordered_map<std::string, std::unique_ptr<RateLimiter>> limiters_;
};

} // namespace ratelimiter
