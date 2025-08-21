#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

namespace scheduler {

using Task = std::function<void()>;

/**
 * Fixed-size Thread Pool
 *
 * N worker threads share a bounded task queue protected by a mutex +
 * condition variable. Workers block on the CV when idle and wake up
 * when tasks are enqueued.
 *
 * Supports graceful shutdown: drains the queue or stops immediately.
 */
class WorkerPool {
public:
    explicit WorkerPool(size_t num_threads);
    ~WorkerPool();

    /**
     * Enqueue a task for execution.
     * @return true if enqueued, false if pool is stopped
     */
    bool enqueue(Task task);

    /// Stop accepting new tasks and wait for in-flight tasks to finish
    void shutdown();

    /// Number of threads
    size_t size() const { return workers_.size(); }

    /// Approximate pending tasks in queue
    size_t pending_tasks() const;

private:
    void worker_loop();

    std::vector<std::thread>        workers_;
    std::queue<Task>                task_queue_;
    mutable std::mutex              queue_mutex_;
    std::condition_variable         cv_;
    std::atomic<bool>               stop_{false};
    std::atomic<uint64_t>           tasks_processed_{0};
};

} // namespace scheduler
