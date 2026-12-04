#include "core/player.h"
#include "io/mcap_reader.h"
#include "publishers/base_publisher.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <thread>

namespace recordplayer {
namespace {

volatile std::sig_atomic_t interrupted = 0;

bool wait_until_due(std::chrono::steady_clock::time_point started, long double seconds) {
    using Seconds = std::chrono::duration<long double>;
    constexpr Seconds interval(0.02L);
    while (!interrupted) {
        const Seconds elapsed = std::chrono::steady_clock::now() - started;
        const auto remaining = Seconds(seconds) - elapsed;
        if (remaining <= Seconds::zero()) {
            return true;
        }
        std::this_thread::sleep_for(std::min(remaining, interval));
    }
    return false;
}

}  // namespace

bool matches_topic(const ReplayOptions& options, std::string_view topic) {
    return options.topics.empty() ||
           std::ranges::find(options.topics, topic) != options.topics.end();
}

void request_stop(int) {
    interrupted = 1;
}

bool stopping() {
    return interrupted != 0;
}

mcap::Timestamp selected_start(const mcap::McapReader& reader, long double seconds) {
    const auto begin = reader.statistics() ? reader.statistics()->messageStartTime : 0;
    const auto offset = seconds * 1'000'000'000.0L;
    const auto room = std::numeric_limits<mcap::Timestamp>::max() - begin;
    if (offset >= static_cast<long double>(room)) {
        return std::numeric_limits<mcap::Timestamp>::max();
    }
    return begin + static_cast<mcap::Timestamp>(std::round(offset));
}

void replay(const std::string& path, const ReplayOptions& options) {
    mcap::McapReader reader;
    open_recording(reader, path);

    auto publisher = make_publisher(options);

    mcap::ReadMessageOptions read_options;
    read_options.startTime = selected_start(reader, options.start_s);
    read_options.topicFilter = [&options](std::string_view topic) {
        return matches_topic(options, topic);
    };
    bool prepared = false;
    do {
        auto messages = reader.readMessages(check_status, read_options);
        auto iter = messages.begin();
        if (iter == messages.end()) {
            throw std::runtime_error("No messages match the topic selection");
        }
        if (!prepared) {
            publisher->prepare(reader);
            prepared = true;
        }

        const auto started = std::chrono::steady_clock::now();
        const auto first_log_time = iter->message.logTime;
        for (; !interrupted && iter != messages.end(); ++iter) {
            const auto timestamp = iter->message.logTime;
            const auto offset = timestamp > first_log_time ? timestamp - first_log_time : 0;
            const auto seconds = static_cast<long double>(offset) / 1'000'000'000 / options.speed;
            if (!wait_until_due(started, seconds)) {
                return;
            }
            publisher->publish(*iter);
        }
        if (!stopping()) {
            publisher->drain();
        }
    } while (options.loop && !interrupted);
}

}  // namespace recordplayer
