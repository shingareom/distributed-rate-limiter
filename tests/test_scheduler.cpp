#include "scheduler/worker_pool.hpp"
#include "scheduler/traffic_scheduler.hpp"
#include "rate_limiter/policy_manager.hpp"
#include <cassert>
#include <iostream>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

using namespace scheduler;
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

// ── WorkerPool Tests ───────────────────────────────────────────────────────────

void test_worker_pool_executes_tasks() {
    WorkerPool pool(4);
    std::atomic<int> counter{0};
    const int N = 100;

    for (int i = 0; i < N; ++i) {
        pool.enqueue([&counter]() {
            counter.fetch_add(1, std::memory_order_relaxed);
        });
    }

    pool.shutdown();
    assert(counter.load() == N && "All tasks should be executed");
}

void test_worker_pool_single_thread() {
    WorkerPool pool(1);
    std::vector<int> order;
    std::mutex mtx;
    const int N = 20;

    for (int i = 0; i < N; ++i) {
        pool.enqueue([&order, &mtx, i]() {
            std::lock_guard<std::mutex> lk(mtx);
            order.push_back(i);
        });
    }

    pool.shutdown();
    assert(static_cast<int>(order.size()) == N);
}

void test_worker_pool_no_enqueue_after_shutdown() {
    WorkerPool pool(2);
    pool.shutdown();
    bool result = pool.enqueue([]() {});
    assert(!result && "Should not accept tasks after shutdown");
}

// ── TrafficScheduler Tests ─────────────────────────────────────────────────────

void test_scheduler_submits_tasks() {
    TrafficScheduler::Config cfg{4, 1000};
    TrafficScheduler sched(cfg);

    std::atomic<int> count{0};
    const int N = 50;
    for (int i = 0; i < N; ++i) {
        sched.submit([&count]() {
            count.fetch_add(1, std::memory_order_relaxed);
        });
    }

    std::this_thread::sleep_for(100ms);
    sched.shutdown();
    assert(count.load() == N);
    assert(sched.submitted_tasks() == static_cast<uint64_t>(N));
}

void test_scheduler_backpressure() {
    // Tiny queue, blocking tasks → trigger back-pressure
    TrafficScheduler::Config cfg{1, 2}; // 1 worker, queue limit = 2
    TrafficScheduler sched(cfg);

    std::atomic<bool> blocker{true};

    // Fill queue with blocking tasks
    for (int i = 0; i < 10; ++i) {
        sched.submit([&blocker]() {
            while (blocker.load()) std::this_thread::yield();
        });
    }

    // Some should be rejected due to back-pressure
    assert(sched.rejected_tasks() > 0 && "Back-pressure should have rejected some tasks");

    blocker.store(false);
    sched.shutdown();
}

// ── PolicyManager Integration Tests ───────────────────────────────────────────

void test_policy_manager_upsert_and_get() {
    ratelimiter::PolicyManager pm;

    ratelimiter::ClientPolicy p;
    p.client_id  = "test_client";
    p.algorithm  = ratelimiter::Algorithm::TOKEN_BUCKET;
    p.max_tokens = 100.0;
    p.refill_rate = 10.0;

    bool is_new = pm.upsert_policy(p);
    assert(is_new && "First insert should return true");

    auto opt = pm.get_policy("test_client");
    assert(opt.has_value());
    assert(opt->max_tokens == 100.0);

    is_new = pm.upsert_policy(p);
    assert(!is_new && "Second upsert should return false (update)");
}

void test_policy_manager_remove() {
    ratelimiter::PolicyManager pm;
    ratelimiter::ClientPolicy p;
    p.client_id = "removable";
    p.algorithm = ratelimiter::Algorithm::SLIDING_WINDOW;
    p.max_requests = 10; p.window_ms = 1000;
    pm.upsert_policy(p);

    assert(pm.remove_policy("removable"));
    assert(!pm.remove_policy("removable") && "Second remove should be false");
    assert(!pm.get_policy("removable").has_value());
}

void test_policy_manager_check_allows() {
    ratelimiter::PolicyManager pm;
    ratelimiter::ClientPolicy p;
    p.client_id = "checker";
    p.algorithm = ratelimiter::Algorithm::TOKEN_BUCKET;
    p.max_tokens = 5.0;
    p.refill_rate = 1.0;
    pm.upsert_policy(p);

    for (int i = 0; i < 5; ++i) {
        auto res = pm.check_request("checker");
        assert(res.allowed && "First 5 requests should be allowed");
    }
    auto res = pm.check_request("checker");
    assert(!res.allowed && "6th request should be denied");
}

void test_policy_manager_default_policy_for_unknown_client() {
    ratelimiter::PolicyManager pm;
    // No policy registered — should auto-create a lenient default
    auto result = pm.check_request("unknown_client");
    assert(result.allowed && "Default policy should be lenient");
}

void test_policy_manager_concurrent_access() {
    ratelimiter::PolicyManager pm;

    // Writer thread
    std::thread writer([&pm]() {
        for (int i = 0; i < 50; ++i) {
            ratelimiter::ClientPolicy p;
            p.client_id  = "clt_" + std::to_string(i);
            p.algorithm  = ratelimiter::Algorithm::TOKEN_BUCKET;
            p.max_tokens = 100.0; p.refill_rate = 100.0;
            pm.upsert_policy(p);
            std::this_thread::yield();
        }
    });

    // Reader threads
    std::vector<std::thread> readers;
    for (int r = 0; r < 4; ++r) {
        readers.emplace_back([&pm]() {
            for (int i = 0; i < 50; ++i) {
                pm.check_request("clt_" + std::to_string(i % 10));
                pm.list_clients();
                std::this_thread::yield();
            }
        });
    }

    writer.join();
    for (auto& rd : readers) rd.join();
    // No crash = PASS
}

// ── main ───────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "═══════════════════════════════════════════════\n";
    std::cout << "  Scheduler & PolicyManager Integration Tests\n";
    std::cout << "═══════════════════════════════════════════════\n";

    RUN_TEST(test_worker_pool_executes_tasks);
    RUN_TEST(test_worker_pool_single_thread);
    RUN_TEST(test_worker_pool_no_enqueue_after_shutdown);
    RUN_TEST(test_scheduler_submits_tasks);
    RUN_TEST(test_scheduler_backpressure);
    RUN_TEST(test_policy_manager_upsert_and_get);
    RUN_TEST(test_policy_manager_remove);
    RUN_TEST(test_policy_manager_check_allows);
    RUN_TEST(test_policy_manager_default_policy_for_unknown_client);
    RUN_TEST(test_policy_manager_concurrent_access);

    std::cout << "═══════════════════════════════════════════════\n";
    std::cout << "  Results: " << tests_passed << "/" << tests_run << " passed\n";
    std::cout << "═══════════════════════════════════════════════\n";

    return (tests_passed == tests_run) ? 0 : 1;
}
