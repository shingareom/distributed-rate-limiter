#include "rate_limiter/token_bucket.hpp"
#include <cassert>
#include <iostream>
#include <thread>
#include <vector>
#include <atomic>
#include <chrono>

using namespace ratelimiter;
using namespace std::chrono_literals;

// ── Test helpers ───────────────────────────────────────────────────────────────

static int tests_run    = 0;
static int tests_passed = 0;

#define TEST(name) void name()
#define RUN_TEST(name) \
    do { \
        ++tests_run; \
        std::cout << "  [TEST] " #name "... "; \
        name(); \
        ++tests_passed; \
        std::cout << "PASS\n"; \
    } while (0)

// ── Tests ──────────────────────────────────────────────────────────────────────

TEST(test_full_bucket_allows_requests) {
    TokenBucket::Config cfg{"client1", 10.0, 1.0};
    TokenBucket tb(cfg);

    // A full bucket should allow 10 requests
    for (int i = 0; i < 10; ++i)
        assert(tb.consume() && "Full bucket should allow request");
}

TEST(test_empty_bucket_denies) {
    TokenBucket::Config cfg{"client2", 5.0, 1.0};
    TokenBucket tb(cfg);

    for (int i = 0; i < 5; ++i) tb.consume();

    // Bucket should now be empty
    assert(!tb.consume() && "Empty bucket should deny request");
    assert(tb.denied_requests() == 1);
}

TEST(test_refill_over_time) {
    TokenBucket::Config cfg{"client3", 10.0, 10.0}; // 10 tokens/sec refill
    TokenBucket tb(cfg);

    // Drain the bucket
    for (int i = 0; i < 10; ++i) tb.consume();
    assert(!tb.consume() && "Should be empty");

    // Wait 200ms → should get ~2 tokens back
    std::this_thread::sleep_for(200ms);
    assert(tb.consume() && "Should have refilled at least 1 token");
}

TEST(test_burst_capacity_limit) {
    // Even after long idle, tokens should not exceed max_tokens
    TokenBucket::Config cfg{"client4", 5.0, 100.0}; // high refill, small bucket
    TokenBucket tb(cfg);

    for (int i = 0; i < 5; ++i) tb.consume();
    std::this_thread::sleep_for(500ms); // let it refill

    // Should have at most 5 tokens (max_tokens cap)
    int count = 0;
    while (tb.consume()) ++count;
    assert(count <= 5 && "Tokens must not exceed max_tokens");
}

TEST(test_stats_tracking) {
    TokenBucket::Config cfg{"client5", 3.0, 1.0};
    TokenBucket tb(cfg);

    tb.consume(); // allowed
    tb.consume(); // allowed
    tb.consume(); // allowed
    tb.consume(); // denied
    tb.consume(); // denied

    assert(tb.total_requests()    == 5);
    assert(tb.accepted_requests() == 3);
    assert(tb.denied_requests()   == 2);
}

TEST(test_reset) {
    TokenBucket::Config cfg{"client6", 5.0, 1.0};
    TokenBucket tb(cfg);
    for (int i = 0; i < 5; ++i) tb.consume();
    assert(!tb.consume());

    tb.reset();
    assert(tb.consume() && "After reset, bucket should be full again");
    assert(tb.total_requests() == 0);
}

TEST(test_concurrent_safety) {
    // Multiple threads hammering a single bucket — verify no data races
    TokenBucket::Config cfg{"concurrent_client", 100.0, 1000.0};
    TokenBucket tb(cfg);

    std::atomic<int> accepted{0};
    std::atomic<int> denied{0};
    const int THREADS  = 8;
    const int REQUESTS = 50;

    std::vector<std::thread> threads;
    for (int t = 0; t < THREADS; ++t) {
        threads.emplace_back([&]() {
            for (int r = 0; r < REQUESTS; ++r) {
                if (tb.consume()) ++accepted;
                else              ++denied;
            }
        });
    }
    for (auto& th : threads) th.join();

    int total = accepted + denied;
    assert(total == THREADS * REQUESTS && "All requests must be counted");
    assert(tb.total_requests() == static_cast<uint64_t>(total));
}

TEST(test_fractional_consume) {
    TokenBucket::Config cfg{"frac_client", 10.0, 5.0};
    TokenBucket tb(cfg);

    // Consume 2.5 tokens at a time
    assert(tb.consume(2.5));
    assert(tb.consume(2.5));
    assert(tb.consume(2.5));
    assert(tb.consume(2.5)); // 10 tokens consumed
    assert(!tb.consume(0.1) && "No tokens left");
}

// ── main ───────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "═══════════════════════════════════════════\n";
    std::cout << "  Token Bucket Algorithm Tests\n";
    std::cout << "═══════════════════════════════════════════\n";

    RUN_TEST(test_full_bucket_allows_requests);
    RUN_TEST(test_empty_bucket_denies);
    RUN_TEST(test_refill_over_time);
    RUN_TEST(test_burst_capacity_limit);
    RUN_TEST(test_stats_tracking);
    RUN_TEST(test_reset);
    RUN_TEST(test_concurrent_safety);
    RUN_TEST(test_fractional_consume);

    std::cout << "═══════════════════════════════════════════\n";
    std::cout << "  Results: " << tests_passed << "/" << tests_run << " passed\n";
    std::cout << "═══════════════════════════════════════════\n";

    return (tests_passed == tests_run) ? 0 : 1;
}
