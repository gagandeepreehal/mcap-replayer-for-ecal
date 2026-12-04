#include "io/fragment_protocol.h"
#include "utils/topic_queue.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <future>
#include <iostream>
#include <stdexcept>

using namespace recordplayer;
using namespace std::chrono_literals;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void verify_independent_topic_queues() {
    std::promise<void> started;
    std::promise<void> resume;
    auto resume_signal = resume.get_future();
    std::vector<std::byte> ordered;
    int fast_count = 0;
    TopicQueue slow(1, [&](std::span<const std::byte> payload) {
        if (payload[0] == std::byte{1}) {
            started.set_value();
            resume_signal.wait();
        }
        ordered.push_back(payload[0]);
    });
    TopicQueue fast(1, [&](std::span<const std::byte>) { ++fast_count; });
    const std::array first{std::byte{1}};
    const std::array second{std::byte{2}};
    const std::array third{std::byte{3}};
    slow.submit(first);
    started.get_future().wait();
    slow.submit(second);
    auto submit = std::async(std::launch::async, [&] { slow.submit(third); });
    fast.submit(first);
    fast.drain();
    const bool backpressure = submit.wait_for(30ms) == std::future_status::timeout;
    resume.set_value();
    submit.get();
    slow.drain();
    require(backpressure, "full topic queue accepted a frame before space was available");
    require(fast_count == 1, "unblocked topic did not publish independently");
    require(ordered == std::vector{std::byte{1}, std::byte{2}, std::byte{3}}, "topic order changed");

    TopicQueue failing(1, [](std::span<const std::byte>) { throw std::runtime_error("delivery failed"); });
    failing.submit(first);
    try {
        failing.drain();
    } catch (const std::runtime_error& error) {
        require(std::string(error.what()) == "delivery failed", "worker error was not preserved");
        return;
    }
    throw std::runtime_error("lost asynchronous worker error");
}

void verify_fragment_protocol() {
    std::vector<std::byte> sample(fragment_payload_size + 13, std::byte{0x36});
    sample.back() = std::byte{0x23};
    const auto first = encode_fragment(sample, 0);
    const auto last = encode_fragment(sample, 1);
    const std::array expected_header{std::byte{2}, std::byte{0}, std::byte{0}, std::byte{0},
                                     std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}};
    require(std::equal(expected_header.begin(), expected_header.end(), last.begin()), "legacy fragment header changed");
    FragmentAssembler receiver;
    require(!receiver.receive(last), "accepted a fragment without its start");
    require(!receiver.receive(first), "returned incomplete payload");
    auto damaged = last;
    damaged[4] = std::byte{2};
    require(!receiver.receive(damaged), "accepted out-of-range index");
    require(!receiver.receive(last), "accepted a fragment after invalidating its sequence");
    require(!receiver.receive(first), "returned incomplete payload after reset");
    const auto joined = receiver.receive(last);
    require(joined && *joined == sample, "fragment round trip changed bytes");
}

int main() {
    try {
        verify_independent_topic_queues();
        verify_fragment_protocol();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
