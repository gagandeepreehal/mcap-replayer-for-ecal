#include "io/mcap_reader.h"

#include <algorithm>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <vector>

namespace recordplayer {

void check_status(const mcap::Status& status) {
    if (!status.ok()) {
        throw std::runtime_error(status.message);
    }
}

void open_recording(mcap::McapReader& reader, const std::string& path) {
    const auto status = reader.open(path);
    if (!status.ok()) {
        throw std::runtime_error("cannot open " + path + ": " + status.message);
    }
    check_status(reader.readSummary(mcap::ReadSummaryMethod::AllowFallbackScan));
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
        for (const auto& view : reader.readMessages(check_status)) {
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

}  // namespace recordplayer
