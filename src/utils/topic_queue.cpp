#include "utils/topic_queue.h"

#include <stdexcept>
#include <utility>

namespace recordplayer {
namespace {

constexpr std::size_t byte_budget = 64U * 1024U * 1024U;

std::size_t checked_capacity(std::size_t value) {
    if (value == 0) {
        throw std::invalid_argument("topic queue capacity must be positive");
    }
    return value;
}

}  // namespace

TopicQueue::TopicQueue(std::size_t capacity, Deliver deliver)
    : capacity_(checked_capacity(capacity)), deliver_(std::move(deliver)), worker_([this] { run(); }) {}

TopicQueue::~TopicQueue() {
    {
        std::lock_guard lock(mutex_);
        closed_ = true;
        clear_pending();
        changed_.notify_all();
    }
    worker_.join();
}

void TopicQueue::submit(std::span<const std::byte> payload) {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [&] {
        const bool fits = frames_.empty() ||
            (payload.size() <= byte_budget && queued_bytes_ <= byte_budget - payload.size());
        return error_ || (frames_.size() < capacity_ && fits);
    });
    check_failure();
    frames_.emplace_back(payload.begin(), payload.end());
    queued_bytes_ += payload.size();
    changed_.notify_all();
}

void TopicQueue::drain() {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return error_ || (frames_.empty() && !active_); });
    check_failure();
}

void TopicQueue::discard() {
    std::unique_lock lock(mutex_);
    clear_pending();
    changed_.notify_all();
    changed_.wait(lock, [this] { return !active_; });
    check_failure();
}

void TopicQueue::run() {
    std::unique_lock lock(mutex_);
    for (;;) {
        changed_.wait(lock, [this] { return closed_ || !frames_.empty(); });
        if (closed_) {
            return;
        }

        auto payload = std::move(frames_.front());
        frames_.pop_front();
        queued_bytes_ -= payload.size();
        active_ = true;
        changed_.notify_all();
        lock.unlock();
        try {
            deliver_(payload);
        } catch (...) {
            lock.lock();
            error_ = std::current_exception();
            active_ = false;
            clear_pending();
            changed_.notify_all();
            return;
        }
        lock.lock();
        active_ = false;
        changed_.notify_all();
    }
}

void TopicQueue::check_failure() const {
    if (error_) {
        std::rethrow_exception(error_);
    }
}

void TopicQueue::clear_pending() {
    frames_.clear();
    queued_bytes_ = 0;
}

}  // namespace recordplayer
