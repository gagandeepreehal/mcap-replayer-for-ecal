#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

namespace recordplayer {

class TopicQueue {
public:
    using Deliver = std::function<void(std::span<const std::byte>)>;

    TopicQueue(std::size_t capacity, Deliver deliver);
    ~TopicQueue();
    TopicQueue(const TopicQueue&) = delete;
    TopicQueue& operator=(const TopicQueue&) = delete;

    void submit(std::span<const std::byte> payload);
    void drain();
    void discard();

private:
    void run();
    void check_failure() const;
    void clear_pending();

    const std::size_t capacity_;
    const Deliver deliver_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::vector<std::byte>> frames_;
    std::size_t queued_bytes_ = 0;
    std::exception_ptr error_;
    bool active_ = false;
    bool closed_ = false;
    std::thread worker_;
};

}  // namespace recordplayer
