#include "recording.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace recordplayer {
namespace {

volatile std::sig_atomic_t interrupted = 0;

void check(const mcap::Status& status) {
    if (!status.ok()) {
        throw std::runtime_error(status.message);
    }
}

void open_recording(mcap::McapReader& reader, const std::string& path) {
    const auto status = reader.open(path);
    if (!status.ok()) {
        throw std::runtime_error("cannot open " + path + ": " + status.message);
    }
    check(reader.readSummary(mcap::ReadSummaryMethod::AllowFallbackScan));
}

void write_json_string(std::ostream& out, std::string_view text) {
    constexpr char hex[] = "0123456789abcdef";
    out << '"';
    for (const unsigned char character : text) {
        if (character == '"' || character == '\\') {
            out << '\\' << character;
        } else if (character < 0x20) {
            out << "\\u00" << hex[character >> 4] << hex[character & 0x0f];
        } else {
            out << character;
        }
    }
    out << '"';
}

class ConsolePublisher final : public Publisher {
public:
    void prepare(const mcap::McapReader&) override {}

    void publish(const mcap::MessageView& view) override {
        std::cout << "{\"topic\":";
        write_json_string(std::cout, view.channel->topic);
        std::cout << ",\"log_time_ns\":" << view.message.logTime
                  << ",\"bytes\":" << view.message.dataSize << "}\n" << std::flush;
        if (!std::cout) {
            throw std::runtime_error("cannot write replay output");
        }
    }
};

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

void inspect(const std::string& path) {
    mcap::McapReader reader;
    open_recording(reader, path);

    const auto& summary = reader.statistics();
    std::uint64_t total = 0;
    std::map<mcap::ChannelId, std::uint64_t> counts;
    if (summary) {
        total = summary->messageCount;
        counts.insert(summary->channelMessageCounts.begin(), summary->channelMessageCounts.end());
    } else {
        for (const auto& view : reader.readMessages(check)) {
            ++total;
            ++counts[view.channel->id];
        }
    }

    if (const auto& header = reader.header()) {
        std::cout << "Profile: " << std::quoted(header->profile)
                  << "\nLibrary: " << std::quoted(header->library) << '\n';
    }
    std::cout << "Messages: " << total << '\n';
    const auto channel_map = reader.channels();
    std::vector<mcap::ChannelPtr> channels;
    channels.reserve(channel_map.size());
    for (const auto& [id, channel] : channel_map) {
        channels.push_back(channel);
    }
    std::ranges::sort(channels, {}, [](const auto& channel) { return channel->id; });
    for (const auto& channel : channels) {
        std::cout << channel->id << '\t' << std::quoted(channel->topic)
                  << '\t' << std::quoted(channel->messageEncoding)
                  << '\t' << counts[channel->id];
        if (const auto schema = reader.schema(channel->schemaId)) {
            std::cout << '\t' << std::quoted(schema->name);
        }
        std::cout << '\n';
    }
}

void replay(const std::string& path, const ReplayOptions& options) {
    mcap::McapReader reader;
    open_recording(reader, path);

    std::unique_ptr<Publisher> publisher;
#ifdef RECORDPLAYER_ENABLE_ECAL
    if (options.use_ecal) {
        publisher = make_ecal_publisher(options);
    }
#endif
    if (!publisher) {
        publisher = std::make_unique<ConsolePublisher>();
    }

    mcap::ReadMessageOptions read_options;
    read_options.topicFilter = [&options](std::string_view topic) {
        return matches_topic(options, topic);
    };
    bool prepared = false;
    do {
        auto messages = reader.readMessages(check, read_options);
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
    } while (options.loop && !interrupted);
}

}  // namespace recordplayer
