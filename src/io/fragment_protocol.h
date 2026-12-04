#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace recordplayer {

inline constexpr std::size_t fragment_payload_size = 1024 * 1024;
inline constexpr std::size_t fragment_max_message_size = 512 * fragment_payload_size;

std::vector<std::byte> encode_fragment(std::span<const std::byte> message, std::uint32_t index);

class FragmentAssembler {
public:
    std::optional<std::vector<std::byte>> receive(std::span<const std::byte> packet);

private:
    void reset();

    std::uint32_t count_ = 0;
    std::uint32_t next_ = 0;
    std::vector<std::byte> payload_;
};

}  // namespace recordplayer
