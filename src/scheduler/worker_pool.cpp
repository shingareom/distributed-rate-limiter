#include "scheduler/worker_pool.hpp"
#include <stdexcept>

namespace scheduler {

WorkerPool::WorkerPool(size_t num_threads) {
    if (num_threads == 0)
        throw std::invalid_argument("num_threads must be > 0");

    workers_.reserve(num_threads);
    for (size_t i = 0; i < num_threads; ++i) {
        workers_.emplace_back([this] { worker_loop(); });
    }
}

WorkerPool::~WorkerPool() {
    shutdown();
}

void WorkerPool::worker_loop() {
    while (true) {
        Task task;
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            cv_.wait(lock, [this] {
                return stop_.load(std::memory_order_relaxed) || !task_queue_.empty();
            });

            if (stop_.load(std::memory_order_relaxed) && task_queue_.empty())
                return;

            task = std::move(task_queue_.front());
            task_queue_.pop();
        }
        task();
        tasks_processed_.fetch_add(1, std::memory_order_relaxed);
    }
}

bool WorkerPool::enqueue(Task task) {
    if (stop_.load(std::memory_order_relaxed))
        return false;

    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        task_queue_.push(std::move(task));
    }
    cv_.notify_one();
    return true;
}

void WorkerPool::shutdown() {
    stop_.store(true, std::memory_order_relaxed);
    cv_.notify_all();
    for (auto& w : workers_) {
        if (w.joinable()) w.join();
    }
}

size_t WorkerPool::pending_tasks() const {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    return task_queue_.size();
}

} // namespace scheduler
