#include "benchmark/benchmark.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <numeric>
#include <sstream>
#include <thread>
#include <vector>
#include <mutex>

namespace benchmark {

Benchmark::Benchmark(ratelimiter::PolicyManager& pm) : pm_(pm) {}

BenchmarkResult Benchmark::run(const BenchmarkConfig& cfg) {
    using namespace std::chrono;
    using Clock = steady_clock;

    // Register benchmark policies for each simulated client
    for (uint32_t c = 0; c < cfg.num_clients; ++c) {
        std::string cid = "bench_client_" + std::to_string(c);
        ratelimiter::ClientPolicy policy;
        policy.client_id   = cid;
        policy.description = "Benchmark client";
        policy.enabled     = true;

        if (cfg.algorithm == "sliding_window") {
            policy.algorithm   = ratelimiter::Algorithm::SLIDING_WINDOW;
            policy.max_requests = cfg.max_requests;
            policy.window_ms    = cfg.window_ms;
        } else {
            policy.algorithm  = ratelimiter::Algorithm::TOKEN_BUCKET;
            policy.max_tokens  = cfg.max_tokens;
            policy.refill_rate = cfg.refill_rate;
        }
        pm_.upsert_policy(policy);
    }

    std::atomic<uint64_t> total_accepted{0};
    std::atomic<uint64_t> total_denied{0};
    std::mutex             latency_mutex;
    std::vector<double>    latencies;
    latencies.reserve(cfg.num_clients * cfg.requests_per_client);

    auto wall_start = Clock::now();

    std::vector<std::thread> threads;
    threads.reserve(cfg.num_clients);

    for (uint32_t c = 0; c < cfg.num_clients; ++c) {
        threads.emplace_back([&, c]() {
            std::string cid = "bench_client_" + std::to_string(c);
            std::vector<double> local_lats;
            local_lats.reserve(cfg.requests_per_client);

            for (uint32_t r = 0; r < cfg.requests_per_client; ++r) {
                auto t0  = Clock::now();
                auto res = pm_.check_request(cid);
                auto t1  = Clock::now();

                double us = duration_cast<microseconds>(t1 - t0).count();
                local_lats.push_back(us);

                if (res.allowed) total_accepted.fetch_add(1, std::memory_order_relaxed);
                else             total_denied.fetch_add(1, std::memory_order_relaxed);
            }

            std::lock_guard<std::mutex> lk(latency_mutex);
            latencies.insert(latencies.end(), local_lats.begin(), local_lats.end());
        });
    }

    for (auto& t : threads) t.join();

    auto wall_end  = Clock::now();
    double dur_ms  = duration_cast<microseconds>(wall_end - wall_start).count() / 1000.0;
    uint32_t total = static_cast<uint32_t>(total_accepted + total_denied);

    // Compute latency stats
    std::sort(latencies.begin(), latencies.end());
    double avg_lat = latencies.empty() ? 0.0 :
        std::accumulate(latencies.begin(), latencies.end(), 0.0) / latencies.size();
    double p99_lat = latencies.empty() ? 0.0 :
        latencies[static_cast<size_t>(latencies.size() * 0.99)];

    BenchmarkResult result;
    result.total_requests  = total;
    result.accepted        = static_cast<uint32_t>(total_accepted.load());
    result.denied          = static_cast<uint32_t>(total_denied.load());
    result.accept_rate     = total > 0 ? static_cast<double>(result.accepted) / total : 1.0;
    result.duration_ms     = dur_ms;
    result.throughput_rps  = (dur_ms > 0) ? (result.accepted / (dur_ms / 1000.0)) : 0.0;
    result.avg_latency_us  = avg_lat;
    result.p99_latency_us  = p99_lat;

    return result;
}

// ── JSON Serialisation ─────────────────────────────────────────────────────────

std::string BenchmarkResult::to_json() const {
    std::ostringstream oss;
    oss << "{"
        << "\"total_requests\":"  << total_requests  << ","
        << "\"accepted\":"        << accepted         << ","
        << "\"denied\":"          << denied           << ","
        << "\"accept_rate\":"     << accept_rate      << ","
        << "\"throughput_rps\":"  << throughput_rps   << ","
        << "\"duration_ms\":"     << duration_ms      << ","
        << "\"avg_latency_us\":"  << avg_latency_us   << ","
        << "\"p99_latency_us\":"  << p99_latency_us
        << "}";
    return oss.str();
}

// ── Simple JSON config parser ──────────────────────────────────────────────────

static std::string extract_string(const std::string& json, const std::string& key) {
    auto kpos = json.find("\"" + key + "\"");
    if (kpos == std::string::npos) return "";
    auto colon = json.find(':', kpos);
    if (colon == std::string::npos) return "";
    auto vstart = json.find('"', colon);
    if (vstart == std::string::npos) return "";
    auto vend = json.find('"', vstart + 1);
    if (vend == std::string::npos) return "";
    return json.substr(vstart + 1, vend - vstart - 1);
}

static double extract_number(const std::string& json, const std::string& key, double def) {
    auto kpos = json.find("\"" + key + "\"");
    if (kpos == std::string::npos) return def;
    auto colon = json.find(':', kpos);
    if (colon == std::string::npos) return def;
    try { return std::stod(json.substr(colon + 1)); }
    catch (...) { return def; }
}

BenchmarkConfig parse_benchmark_config(const std::string& json) {
    BenchmarkConfig cfg;
    auto nc = extract_number(json, "clients",             cfg.num_clients);
    auto rpc= extract_number(json, "requests_per_client", cfg.requests_per_client);
    auto mt = extract_number(json, "max_tokens",          cfg.max_tokens);
    auto rr = extract_number(json, "refill_rate",         cfg.refill_rate);
    auto mr = extract_number(json, "max_requests",        cfg.max_requests);
    auto wm = extract_number(json, "window_ms",           cfg.window_ms);
    auto al = extract_string(json, "algorithm");

    cfg.num_clients          = static_cast<uint32_t>(nc);
    cfg.requests_per_client  = static_cast<uint32_t>(rpc);
    cfg.max_tokens           = mt;
    cfg.refill_rate          = rr;
    cfg.max_requests         = static_cast<uint32_t>(mr);
    cfg.window_ms            = static_cast<uint32_t>(wm);
    if (!al.empty()) cfg.algorithm = al;

    return cfg;
}

} // namespace benchmark
