#include "recording.h"

#include <cmath>
#include <csignal>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

void print_usage(std::ostream& out) {
    out << "Usage:\n"
        << "  mcap-player inspect FILE\n"
        << "  mcap-player replay FILE [--speed N] [--topic NAME]... [--loop]\n"
        << "                          [--ecal [--topic-prefix PREFIX]]\n"
        << "\nReplay writes one JSON line per message unless --ecal is selected.\n"
        << "Speed is a positive multiplier. Topic selection is an exact match.\n";
}

std::string take_value(int argc, char** argv, int& index) {
    if (index + 1 >= argc || std::string_view(argv[index + 1]).starts_with("--")) {
        throw std::invalid_argument(std::string(argv[index]) + " requires a value");
    }
    return argv[++index];
}

recordplayer::ReplayOptions parse_replay_options(int argc, char** argv) {
    recordplayer::ReplayOptions options;
    for (int index = 3; index < argc; ++index) {
        const std::string_view flag = argv[index];
        if (flag == "--speed" || flag == "-s") {
            const auto value = take_value(argc, argv, index);
            std::size_t used = 0;
            try {
                options.speed = std::stod(value, &used);
            } catch (const std::exception&) {
                throw std::invalid_argument("speed must be a finite positive number");
            }
            if (used != value.size() || !std::isfinite(options.speed) || options.speed <= 0) {
                throw std::invalid_argument("speed must be a finite positive number");
            }
        } else if (flag == "--topic" || flag == "-t") {
            options.topics.push_back(take_value(argc, argv, index));
        } else if (flag == "--loop" || flag == "-l") {
            options.loop = true;
        } else if (flag == "--ecal") {
            options.use_ecal = true;
        } else if (flag == "--topic-prefix") {
            options.topic_prefix = take_value(argc, argv, index);
        } else {
            throw std::invalid_argument("unknown replay option " + std::string(flag));
        }
    }
    if (!options.topic_prefix.empty() && !options.use_ecal) {
        throw std::invalid_argument("--topic-prefix requires --ecal");
    }
#ifndef RECORDPLAYER_ENABLE_ECAL
    if (options.use_ecal) {
        throw std::invalid_argument("eCAL support is disabled. Build with -DRECORDPLAYER_ENABLE_ECAL=ON");
    }
#endif
    return options;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && (std::string_view(argv[1]) == "--help" || std::string_view(argv[1]) == "-h")) {
        print_usage(std::cout);
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::cout << "mcap-player " RECORDPLAYER_VERSION "\n";
        return 0;
    }
    if (argc < 3) {
        print_usage(std::cerr);
        return 2;
    }

    try {
        const std::string_view command = argv[1];
        if (command == "inspect" || command == "--info") {
            if (argc != 3) {
                throw std::invalid_argument("inspect takes exactly one MCAP file");
            }
            recordplayer::inspect(argv[2]);
        } else if (command == "replay") {
            const auto options = parse_replay_options(argc, argv);
            std::signal(SIGINT, recordplayer::request_stop);
            std::signal(SIGTERM, recordplayer::request_stop);
            recordplayer::replay(argv[2], options);
        } else {
            throw std::invalid_argument("unknown command " + std::string(command));
        }
    } catch (const std::invalid_argument& error) {
        std::cerr << "mcap-player: " << error.what() << '\n';
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "mcap-player: " << error.what() << '\n';
        return 1;
    }
}
