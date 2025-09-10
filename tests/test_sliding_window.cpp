#include "rate_limiter/sliding_window.hpp"
#include <cassert>
#include <iostream>
#include <thread>
#include <vector>
#include <atomic>
#include <chrono>

using namespace ratelimiter;
using namespace std::chrono_literals;

static int tests_run    = 0;
static int tests_passed = 0;

#define RUN_TEST(name) \
    do { \
        ++tests_run; \
        std::cout << "  [TEST] " #name "... "; \
        name(); \
        ++tests_passed; \
        std::cout << "PASS\n"; \
    } while (0)

// ── Tests ──────────────────────────────────────────────────────────────────────

void test_basic_allow() {
    SlidingWindow::Config cfg{"sw_client1", 5, 1000};
    SlidingWindow sw(cfg);

    for (int i = 0; i < 5; ++i)
        assert(sw.allow() && "Should allow first 5 requests");
}

void test_deny_when_full() {
    SlidingWindow::Config cfg{"sw_client2", 3, 1000};
    SlidingWindow sw(cfg);

    sw.allow(); sw.allow(); sw.allow();
    assert(!sw.allow() && "4th request should be denied");
    assert(sw.denied_requests() == 1);
}

void test_window_expiry() {
    SlidingWindow::Config cfg{"sw_client3", 3, 200}; // 200ms window
    SlidingWindow sw(cfg);

    sw.allow(); sw.allow(); sw.allow();
    assert(!sw.allow() && "Should be denied at limit");

    // Wait for the window to expire
    std::this_thread::sleep_for(250ms);
    assert(sw.allow() && "After window expiry, should be allowed again");
}

void test_remaining_count() {
    SlidingWindow::Config cfg{"sw_client4", 10, 1000};
    SlidingWindow sw(cfg);

    assert(sw.remaining() == 10);
    sw.allow();
    assert(sw.remaining() == 9);
    sw.allow();
    assert(sw.remaining() == 8);
}

void test_retry_after_nonzero_when_full() {
    SlidingWindow::Config cfg{"sw_client5", 2, 1000};
    SlidingWindow sw(cfg);

    sw.allow(); sw.allow(); // fill window
    assert(!sw.allow());   // denied

    int64_t ra = sw.retry_after_ms();
    assert(ra > 0 && ra <= 1000 && "retry_after_ms should be within window");
}

void test_stats() {
    SlidingWindow::Config cfg{"sw_client6", 2, 1000};
    SlidingWindow sw(cfg);

    sw.allow(); sw.allow(); // 2 accepted
    sw.allow(); sw.allow(); // 2 denied

    assert(sw.total_requests()    == 4);
    assert(sw.accepted_requests() == 2);
    assert(sw.denied_requests()   == 2);
}

void test_reset() {
    SlidingWindow::Config cfg{"sw_client7", 2, 1000};
    SlidingWindow sw(cfg);
    sw.allow(); sw.allow();
    assert(!sw.allow());

    sw.reset();
    assert(sw.allow() && "After reset, should allow again");
    assert(sw.total_requests() == 0);
}

void test_concurrent_safety() {
    SlidingWindow::Config cfg{"sw_concurrent", 100, 2000};
    SlidingWindow sw(cfg);

    std::atomic<int> accepted{0};
    std::atomic<int> denied{0};
    const int THREADS  = 8;
    const int REQUESTS = 25;

    std::vector<std::thread> threads;
    for (int t = 0; t < THREADS; ++t) {
        threads.emplace_back([&]() {
            for (int r = 0; r < REQUESTS; ++r) {
                if (sw.allow()) ++accepted;
                else            ++denied;
            }
        });
    }
    for (auto& th : threads) th.join();

    int total = accepted + denied;
    assert(total == THREADS * REQUESTS);
    // At most max_requests accepted per window
    assert(accepted <= 100);
}

void test_sliding_vs_fixed_window_boundary() {
    // Demonstrate sliding window has no boundary burst problem.
    // In a fixed window, you can burst 2x at the boundary.
    // In sliding window, the limit is strictly max_requests in any window_ms span.
    SlidingWindow::Config cfg{"sw_boundary", 5, 500};
    SlidingWindow sw(cfg);

    // Fill the window
    for (int i = 0; i < 5; ++i) assert(sw.allow());

    // Immediately after, should be denied
    assert(!sw.allow());

    // Wait just past half window — still denied (old requests still in window)
    std::this_thread::sleep_for(300ms);
    assert(!sw.allow() && "Old requests still in window — must be denied");

    // Wait past full window — should be allowed now
    std::this_thread::sleep_for(250ms);
    assert(sw.allow() && "All old requests expired — should be allowed");
}

// ── main ───────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "═══════════════════════════════════════════\n";
    std::cout << "  Sliding Window Algorithm Tests\n";
    std::cout << "═══════════════════════════════════════════\n";

    RUN_TEST(test_basic_allow);
    RUN_TEST(test_deny_when_full);
    RUN_TEST(test_window_expiry);
    RUN_TEST(test_remaining_count);
    RUN_TEST(test_retry_after_nonzero_when_full);
    RUN_TEST(test_stats);
    RUN_TEST(test_reset);
    RUN_TEST(test_concurrent_safety);
    RUN_TEST(test_sliding_vs_fixed_window_boundary);

    std::cout << "═══════════════════════════════════════════\n";
    std::cout << "  Results: " << tests_passed << "/" << tests_run << " passed\n";
    std::cout << "═══════════════════════════════════════════\n";

    return (tests_passed == tests_run) ? 0 : 1;
}
