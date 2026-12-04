#include <mcap/writer.hpp>

#include <array>
#include <iostream>
#include <string_view>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 2 && argc != 3) {
        return 2;
    }

    mcap::McapWriter writer;
    mcap::McapWriterOptions options("synthetic");
    const auto mode = argc == 3 ? std::string_view(argv[2]) : std::string_view("zstd");
    options.compression = mode == "lz4" ? mcap::Compression::Lz4 : mcap::Compression::Zstd;
    options.forceCompression = true;
    if (mode == "no-summary") {
        options.noSummary = true;
    }
    const auto status = writer.open(argv[1], options);
    if (!status.ok()) {
        std::cerr << status.message << '\n';
        return 1;
    }

    mcap::Channel alpha("/example/alpha", "application/octet-stream", 0);
    mcap::Channel beta("/example/beta", "application/octet-stream", 0);
    writer.addChannel(alpha);
    writer.addChannel(beta);
    constexpr std::array data{std::byte{0x61}, std::byte{0x62}, std::byte{0x63}};
    std::vector<std::byte> large;
    if (mode == "large") {
        large.resize(2 * 1024 * 1024 + 77);
        for (std::size_t index = 0; index < large.size(); ++index) {
            large[index] = static_cast<std::byte>(index % 251);
        }
    }
    const unsigned count = large.empty() ? 3 : 1;
    for (std::uint32_t index = 0; index < count; ++index) {
        mcap::Message message{};
        message.channelId = index == 1 ? beta.id : alpha.id;
        message.sequence = index;
        message.logTime = (index + 1) * 1'000'000ULL;
        message.publishTime = message.logTime;
        message.data = large.empty() ? data.data() : large.data();
        message.dataSize = large.empty() ? (index == 2 ? 0 : data.size()) : large.size();
        const auto written = writer.write(message);
        if (!written.ok()) {
            std::cerr << written.message << '\n';
            return 1;
        }
    }
    writer.close();
}
