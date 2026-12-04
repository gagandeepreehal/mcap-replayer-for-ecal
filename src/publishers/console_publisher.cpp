#include "publishers/base_publisher.h"
#include "core/player.h"

#include <iostream>
#include <stdexcept>

namespace recordplayer {
namespace {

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
        count_published();
    }
};

}  // namespace

std::unique_ptr<Publisher> make_publisher(const ReplayOptions& options) {
#ifdef RECORDPLAYER_ENABLE_ECAL
    if (options.use_ecal) {
        return make_ecal_publisher(options);
    }
#else
    (void)options;
#endif
    return std::make_unique<ConsolePublisher>();
}

}  // namespace recordplayer
