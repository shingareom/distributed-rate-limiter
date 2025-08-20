#include "rate_limiter/policy_manager.hpp"
#include <stdexcept>
#include <numeric>

namespace ratelimiter {

// ── Internal helper ────────────────────────────────────────────────────────────

RateLimiter PolicyManager::make_limiter(const ClientPolicy& p) const {
    if (p.algorithm == Algorithm::TOKEN_BUCKET) {
        TokenBucket::Config cfg;
        cfg.client_id   = p.client_id;
        cfg.max_tokens  = p.max_tokens;
        cfg.refill_rate = p.refill_rate;
        return RateLimiter(p.client_id, cfg);
    } else {
        SlidingWindow::Config cfg;
        cfg.client_id    = p.client_id;
        cfg.max_requests = p.max_requests;
        cfg.window_ms    = p.window_ms;
        return RateLimiter(p.client_id, cfg);
    }
}

// ── CRUD ───────────────────────────────────────────────────────────────────────

bool PolicyManager::upsert_policy(const ClientPolicy& policy) {
    std::unique_lock lock(rw_mutex_);
    bool is_new = (policies_.find(policy.client_id) == policies_.end());
    policies_[policy.client_id]  = policy;
    limiters_[policy.client_id]  = std::make_unique<RateLimiter>(make_limiter(policy));
    return is_new;
}

bool PolicyManager::remove_policy(const std::string& client_id) {
    std::unique_lock lock(rw_mutex_);
    auto it = policies_.find(client_id);
    if (it == policies_.end()) return false;
    policies_.erase(it);
    limiters_.erase(client_id);
    return true;
}

std::optional<ClientPolicy> PolicyManager::get_policy(const std::string& client_id) const {
    std::shared_lock lock(rw_mutex_);
    auto it = policies_.find(client_id);
    if (it == policies_.end()) return std::nullopt;
    return it->second;
}

std::vector<std::string> PolicyManager::list_clients() const {
    std::shared_lock lock(rw_mutex_);
    std::vector<std::string> result;
    result.reserve(policies_.size());
    for (auto& [id, _] : policies_) result.push_back(id);
    return result;
}

// ── Rate limit check ───────────────────────────────────────────────────────────

RateLimitResult PolicyManager::check_request(const std::string& client_id) {
    {
        std::shared_lock lock(rw_mutex_);
        auto it = limiters_.find(client_id);
        if (it != limiters_.end()) {
            return it->second->check_request();
        }
    }

    // No policy → create a default lenient policy on-the-fly
    ClientPolicy default_policy;
    default_policy.client_id   = client_id;
    default_policy.algorithm   = Algorithm::TOKEN_BUCKET;
    default_policy.max_tokens  = 1000.0;
    default_policy.refill_rate = 100.0;
    default_policy.description = "Auto-created default policy";
    upsert_policy(default_policy);

    std::shared_lock lock(rw_mutex_);
    return limiters_.at(client_id)->check_request();
}

// ── Global stats ───────────────────────────────────────────────────────────────

PolicyManager::GlobalStats PolicyManager::global_stats() const {
    std::shared_lock lock(rw_mutex_);
    GlobalStats gs{};
    gs.total_clients = limiters_.size();
    for (auto& [id, limiter] : limiters_) {
        gs.total_requests += limiter->total_requests();
        gs.total_accepted += limiter->accepted_requests();
        gs.total_denied   += limiter->denied_requests();
    }
    gs.overall_accept_rate = (gs.total_requests > 0)
        ? static_cast<double>(gs.total_accepted) / gs.total_requests
        : 1.0;
    return gs;
}

} // namespace ratelimiter
