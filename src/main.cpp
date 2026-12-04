#include "config/command_line_parser.h"
#include "interfaces/cli_interface.h"
#include "io/mcap_reader.h"

#include <csignal>
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) {
    if (argc == 2 && (std::string_view(argv[1]) == "--help" || std::string_view(argv[1]) == "-h")) {
        recordplayer::print_usage(std::cout);
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::cout << "mcap-player " RECORDPLAYER_VERSION "\n";
        return 0;
    }
    if (argc < 2) {
        recordplayer::print_usage(std::cerr);
        return 2;
    }

    try {
        const auto command = recordplayer::parse_command(argc, argv);
        if (command.mode == recordplayer::Mode::inspect) {
            recordplayer::inspect(command.path);
        } else {
            std::signal(SIGINT, recordplayer::request_stop);
            std::signal(SIGTERM, recordplayer::request_stop);
            if (command.mode == recordplayer::Mode::interactive) {
                recordplayer::interact(command.path, command.options);
            } else {
                recordplayer::replay(command.path, command.options);
            }
        }
    } catch (const std::invalid_argument& error) {
        std::cerr << "mcap-player: " << error.what() << '\n';
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "mcap-player: " << error.what() << '\n';
        return 1;
    }
}
