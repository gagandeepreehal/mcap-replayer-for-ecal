#pragma once

#include <mcap/reader.hpp>
#include <string>

namespace recordplayer {
void check_status(const mcap::Status& status);
void open_recording(mcap::McapReader& reader, const std::string& path);
void inspect(const std::string& path);
}
