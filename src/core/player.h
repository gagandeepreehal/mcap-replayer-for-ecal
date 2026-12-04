#pragma once

#include <mcap/reader.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace recordplayer {

enum class FragmentMode { disabled, fallback, force };

struct ReplayOptions {
    double speed = 1.0;
    long double start_s = 0;
    std::vector<std::string> topics;
    bool loop = false;
    bool use_ecal = false;
    std::string topic_prefix;
    std::size_t ecal_queue_depth = 0;
    FragmentMode fragments = FragmentMode::disabled;
    std::string ecal_unit_name = "mcap-player";
};

bool matches_topic(const ReplayOptions& options, std::string_view topic);
bool stopping();
void request_stop(int);
mcap::Timestamp selected_start(const mcap::McapReader& reader, long double seconds);
void replay(const std::string& path, const ReplayOptions& options);

}  // namespace recordplayer
