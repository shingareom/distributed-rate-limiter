#pragma once

#include "scheduler/worker_pool.hpp"
#include <atomic>
#include <functional>
#include <memory>

namespace scheduler {

/**
 * Traffic Scheduler
 *
 * Wraps a WorkerPool and adds:
 *  - Bounded queue with back-pressure (reject when full)
 *  - Metrics: accepted, rejected, processed task counts
 *
 * Provides the concurrency backbone for the HTTP server:
 * each accepted TCP connection is submitted as a Task.
 */
class TrafficScheduler {
public:
    struct Config {
        size_t num_workers    = 8;
        size_t max_queue_size = 4096;  ///< Back-pressure limit
    };

    explicit TrafficScheduler(const Config& config);
    ~TrafficScheduler();

    /**
     * Submit a task. Returns false and increments rejected count
     * if the queue is at capacity (back-pressure).
     */
    bool submit(Task task);

    /// Drain and stop
    void shutdown();

    // ── Metrics ───────────────────────────────────────────────────────────────
    uint64_t submitted_tasks()  const { return submitted_.load(); }
    uint64_t rejected_tasks()   const { return rejected_.load(); }
    uint64_t pending_tasks()    const;

private:
    Config                       config_;
    std::unique_ptr<WorkerPool>  pool_;
    std::atomic<uint64_t>        submitted_{0};
    std::atomic<uint64_t>        rejected_{0};
};

} // namespace scheduler
