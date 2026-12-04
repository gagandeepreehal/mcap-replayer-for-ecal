#include "config/command_line_parser.h"

#include <charconv>
#include <cmath>
#include <limits>
#include <ostream>
#include <stdexcept>

namespace recordplayer {
namespace {

std::string take_value(int argc, char** argv, int& index) {
    if (index + 1 >= argc || std::string_view(argv[index + 1]).starts_with("--")) {
        throw std::invalid_argument(std::string(argv[index]) + " requires a value");
    }
    return argv[++index];
}

std::size_t queue_depth(std::string_view text) {
    unsigned depth = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), depth);
    if (error != std::errc{} || end != text.data() + text.size() || depth < 1 || depth > 4096) {
        throw std::invalid_argument("eCAL queue depth must be an integer from 1 to 4096");
    }
    return depth;
}

FragmentMode fragment_mode(std::string_view text) {
    if (text == "fallback") {
        return FragmentMode::fallback;
    }
    if (text == "force") {
        return FragmentMode::force;
    }
    throw std::invalid_argument("eCAL fragment mode must be fallback or force");
}

void add_topics(std::vector<std::string>& topics, std::string_view names) {
    for (;;) {
        const auto comma = names.find(',');
        const auto name = names.substr(0, comma);
        if (name.empty()) {
            throw std::invalid_argument("--topics must contain nonempty topic names");
        }
        topics.emplace_back(name);
        if (comma == std::string_view::npos) {
            return;
        }
        names.remove_prefix(comma + 1);
    }
}

}  // namespace

void print_usage(std::ostream& out) {
    out << "Usage:\n"
        << "  mcap-player inspect FILE\n"
        << "  mcap-player replay FILE [--speed N] [--start SECONDS] [--loop]\n"
        << "                          [--topic NAME]... [--topics NAME,NAME]\n"
        << "                          [--ecal [--topic-prefix PREFIX] [--ecal-unit-name NAME]\n"
        << "                                  [--ecal-queue-depth N] [--ecal-fragments fallback|force]]\n"
        << "  mcap-player [--interactive] FILE [REPLAY OPTIONS]\n"
        << "\nReplay writes one JSON line per message unless --ecal is selected.\n";
}

long double parse_number(const std::string& text, bool allow_zero, std::string_view label) {
    std::size_t used = 0;
    try {
        const auto value = std::stold(text, &used);
        if (used == text.size() && std::isfinite(value) && (value > 0 || (allow_zero && value == 0)) &&
            value <= std::numeric_limits<double>::max() &&
            (allow_zero || static_cast<double>(value) > 0)) {
            return value;
        }
    } catch (const std::exception&) {
    }
    throw std::invalid_argument(std::string(label) + (allow_zero
        ? " must be a finite nonnegative number" : " must be a finite positive number"));
}

Command parse_command(int argc, char** argv) {
    Command command;
    auto& options = command.options;
    int first = 1;
    const std::string_view alias = argv[first];
    if (alias == "inspect" || alias == "--info") {
        if (argc != 3) {
            throw std::invalid_argument("inspect takes exactly one MCAP file");
        }
        command.mode = Mode::inspect;
        command.path = argv[2];
        return command;
    }
    if (alias == "replay") {
        ++first;
    }

    bool headless = false;
    bool unit_name_selected = false;
    for (int index = first; index < argc; ++index) {
        const std::string_view flag = argv[index];
        if (flag == "--speed" || flag == "-s") {
            options.speed = static_cast<double>(parse_number(take_value(argc, argv, index), false, "speed"));
        } else if (flag == "--start") {
            options.start_s = parse_number(take_value(argc, argv, index), true, "start time");
        } else if (flag == "--topic") {
            options.topics.push_back(take_value(argc, argv, index));
        } else if (flag == "--topics" || flag == "-t") {
            add_topics(options.topics, take_value(argc, argv, index));
        } else if (flag == "--loop" || flag == "-l") {
            options.loop = true;
        } else if (flag == "--interactive" || flag == "-i") {
            command.mode = Mode::interactive;
        } else if (flag == "--non-interactive") {
            headless = true;
        } else if (flag == "--info") {
            command.mode = Mode::inspect;
        } else if (flag == "--ecal") {
            options.use_ecal = true;
        } else if (flag == "--topic-prefix") {
            options.topic_prefix = take_value(argc, argv, index);
        } else if (flag == "--ecal-unit-name") {
            options.ecal_unit_name = take_value(argc, argv, index);
            unit_name_selected = true;
        } else if (flag == "--ecal-queue-depth") {
            options.ecal_queue_depth = queue_depth(take_value(argc, argv, index));
        } else if (flag == "--ecal-fragments") {
            options.fragments = fragment_mode(take_value(argc, argv, index));
        } else if (!flag.starts_with('-') && command.path.empty()) {
            command.path = flag;
        } else {
            throw std::invalid_argument("unknown replay option " + std::string(flag));
        }
    }
    if (command.path.empty()) {
        throw std::invalid_argument("supply an MCAP file");
    }
    if (headless && command.mode == Mode::interactive) {
        command.mode = Mode::replay;
    }
    if (!options.use_ecal && (!options.topic_prefix.empty() || unit_name_selected ||
                              options.ecal_queue_depth || options.fragments != FragmentMode::disabled)) {
        throw std::invalid_argument("eCAL publisher options require --ecal");
    }
#ifndef RECORDPLAYER_ENABLE_ECAL
    if (options.use_ecal) {
        throw std::invalid_argument("eCAL support is disabled. Build with -DRECORDPLAYER_ENABLE_ECAL=ON");
    }
#endif
    return command;
}

}  // namespace recordplayer
