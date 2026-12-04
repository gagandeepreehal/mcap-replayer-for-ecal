#include "io/fragment_protocol.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace recordplayer {
namespace {

constexpr std::size_t header_size = 8;
constexpr std::size_t max_fragments = fragment_max_message_size / fragment_payload_size;

std::uint32_t read_word(std::span<const std::byte> bytes) {
    std::uint32_t value = 0;
    for (unsigned index = 0; index < 4; ++index) {
        value |= std::to_integer<std::uint32_t>(bytes[index]) << (8 * index);
    }
    return value;
}

void write_word(std::span<std::byte> bytes, std::uint32_t value) {
    for (unsigned index = 0; index < 4; ++index) {
        bytes[index] = static_cast<std::byte>((value >> (8 * index)) & 0xff);
    }
}

}  // namespace

std::vector<std::byte> encode_fragment(std::span<const std::byte> message, std::uint32_t index) {
    if (message.size() <= fragment_payload_size || message.size() > fragment_max_message_size) {
        throw std::invalid_argument("eCAL fragmenting requires a message larger than 1 MiB and at most 512 MiB");
    }
    const auto count = (message.size() + fragment_payload_size - 1) / fragment_payload_size;
    if (index >= count) {
        throw std::invalid_argument("eCAL fragment index is out of range");
    }
    const auto offset = static_cast<std::size_t>(index) * fragment_payload_size;
    const auto data = message.subspan(offset, std::min(fragment_payload_size, message.size() - offset));
    std::vector<std::byte> packet(header_size + data.size());
    write_word(packet, static_cast<std::uint32_t>(count));
    write_word(std::span(packet).subspan(4), index);
    std::ranges::copy(data, packet.begin() + header_size);
    return packet;
}

std::optional<std::vector<std::byte>> FragmentAssembler::receive(std::span<const std::byte> packet) {
    if (packet.size() <= header_size || packet.size() > header_size + fragment_payload_size) {
        reset();
        return std::nullopt;
    }
    const auto count = read_word(packet);
    const auto index = read_word(packet.subspan(4));
    const auto data = packet.subspan(header_size);
    if (count < 2 || count > max_fragments || index >= count ||
        (index + 1 < count && data.size() != fragment_payload_size)) {
        reset();
        return std::nullopt;
    }
    if (index == 0) {
        reset();
        count_ = count;
    }
    if (count != count_ || index != next_) {
        reset();
        return std::nullopt;
    }
    payload_.insert(payload_.end(), data.begin(), data.end());
    if (++next_ < count_) {
        return std::nullopt;
    }
    auto complete = std::move(payload_);
    reset();
    return complete;
}

void FragmentAssembler::reset() {
    payload_.clear();
    count_ = 0;
    next_ = 0;
}

}  // namespace recordplayer
