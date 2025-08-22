#include "scheduler/traffic_scheduler.hpp"

namespace scheduler {

TrafficScheduler::TrafficScheduler(const Config& config)
    : config_(config)
    , pool_(std::make_unique<WorkerPool>(config.num_workers))
{}

TrafficScheduler::~TrafficScheduler() {
    shutdown();
}

bool TrafficScheduler::submit(Task task) {
    // Back-pressure: reject if queue is at capacity
    if (pool_->pending_tasks() >= config_.max_queue_size) {
        rejected_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    submitted_.fetch_add(1, std::memory_order_relaxed);
    return pool_->enqueue(std::move(task));
}

void TrafficScheduler::shutdown() {
    pool_->shutdown();
}

uint64_t TrafficScheduler::pending_tasks() const {
    return static_cast<uint64_t>(pool_->pending_tasks());
}

} // namespace scheduler
