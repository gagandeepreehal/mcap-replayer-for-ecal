#pragma once

#include "core/player.h"
#include <iosfwd>

namespace recordplayer {

enum class Mode { replay, inspect, interactive };

struct Command {
    Mode mode = Mode::replay;
    std::string path;
    ReplayOptions options;
};

void print_usage(std::ostream& out);
long double parse_number(const std::string& text, bool allow_zero, std::string_view label);
Command parse_command(int argc, char** argv);

}  // namespace recordplayer
