#pragma once

#include <mcap/reader.hpp>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace recordplayer {

struct ReplayOptions {
    double speed = 1.0;
    std::vector<std::string> topics;
    bool loop = false;
    bool use_ecal = false;
    std::string topic_prefix;
};

class Publisher {
public:
    virtual ~Publisher() = default;
    virtual void prepare(const mcap::McapReader& reader) = 0;
    virtual void publish(const mcap::MessageView& view) = 0;
};

#ifdef RECORDPLAYER_ENABLE_ECAL
std::unique_ptr<Publisher> make_ecal_publisher(const ReplayOptions& options);
#endif

bool matches_topic(const ReplayOptions& options, std::string_view topic);
void request_stop(int);
void inspect(const std::string& path);
void replay(const std::string& path, const ReplayOptions& options);

}  // namespace recordplayer
