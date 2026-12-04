#pragma once

#include <mcap/reader.hpp>
#include <atomic>
#include <memory>

namespace recordplayer {

struct ReplayOptions;

class Publisher {
public:
    virtual ~Publisher() = default;
    virtual void prepare(const mcap::McapReader& reader) = 0;
    virtual void publish(const mcap::MessageView& view) = 0;
    virtual void drain() {}
    virtual void discard_pending() {}

    std::uint64_t published_count() const { return published_.load(std::memory_order_relaxed); }

protected:
    void count_published() { published_.fetch_add(1, std::memory_order_relaxed); }

private:
    std::atomic_uint64_t published_{0};
};

std::unique_ptr<Publisher> make_publisher(const ReplayOptions& options);
#ifdef RECORDPLAYER_ENABLE_ECAL
std::unique_ptr<Publisher> make_ecal_publisher(const ReplayOptions& options);
#endif

}  // namespace recordplayer
