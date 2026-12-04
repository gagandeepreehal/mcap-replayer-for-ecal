#pragma once

#include <mcap/reader.hpp>
#include <memory>

namespace recordplayer {

struct ReplayOptions;

class Publisher {
public:
    virtual ~Publisher() = default;
    virtual void prepare(const mcap::McapReader& reader) = 0;
    virtual void publish(const mcap::MessageView& view) = 0;
};

std::unique_ptr<Publisher> make_publisher(const ReplayOptions& options);
#ifdef RECORDPLAYER_ENABLE_ECAL
std::unique_ptr<Publisher> make_ecal_publisher(const ReplayOptions& options);
#endif

}  // namespace recordplayer
