#pragma once

#include "rate_limiter/policy_manager.hpp"
#include <string>
#include <cstdint>

namespace benchmark {

/**
 * Benchmark Configuration
 */
struct BenchmarkConfig {
    uint32_t    num_clients     = 10;       ///< Simulated concurrent clients
    uint32_t    requests_per_client = 100;  ///< Requests each client sends
    std::string algorithm       = "token_bucket"; ///< "token_bucket" | "sliding_window"
    double      max_tokens      = 50.0;
    double      refill_rate     = 20.0;
    uint32_t    max_requests    = 50;
    uint32_t    window_ms       = 1000;
};

/**
 * Benchmark Result
 */
struct BenchmarkResult {
    uint32_t total_requests;
    uint32_t accepted;
    uint32_t denied;
    double   accept_rate;       ///< 0.0–1.0
    double   throughput_rps;    ///< accepted requests per second
    double   duration_ms;
    double   avg_latency_us;    ///< average per-request latency (microseconds)
    double   p99_latency_us;    ///< 99th-percentile latency (microseconds)

    /// Serialize to JSON string
    std::string to_json() const;
};

/**
 * Traffic Simulator / Benchmarker
 *
 * Spawns `num_clients` threads, each firing `requests_per_client` requests
 * against the PolicyManager. Measures throughput, latency distribution,
 * and accept/reject ratios.
 *
 * Uses std::atomic counters for lock-free metric aggregation.
 */
class Benchmark {
public:
    explicit Benchmark(ratelimiter::PolicyManager& pm);

    /**
     * Run the benchmark with the given config.
     * Blocks until all threads complete.
     */
    BenchmarkResult run(const BenchmarkConfig& cfg);

private:
    ratelimiter::PolicyManager& pm_;
};

/**
 * Parse a BenchmarkConfig from a JSON string (simple hand-rolled parser).
 */
BenchmarkConfig parse_benchmark_config(const std::string& json);

} // namespace benchmark
