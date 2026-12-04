#include "interfaces/cli_interface.h"
#include "config/command_line_parser.h"
#include "io/mcap_reader.h"
#include "publishers/base_publisher.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cctype>
#include <iostream>
#include <optional>
#include <poll.h>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <unistd.h>

namespace recordplayer {
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto nanoseconds_per_second = 1'000'000'000.0L;

class Session {
public:
    Session(const std::string& path, ReplayOptions options) : options_(std::move(options)) {
        open_recording(reader_, path);
        start_ = selected_start(reader_, options_.start_s);
        read_options_.topicFilter = [this](std::string_view topic) { return matches_topic(options_, topic); };
        seek(start_);
        if (!has_message()) {
            throw std::runtime_error("No messages match the topic selection or start time");
        }
        publisher_ = make_publisher(options_);
        publisher_->prepare(reader_);
    }

    void play() {
        if (playing_) {
            return;
        }
        if (!has_message()) {
            seek(start_);
        }
        started_ = Clock::now();
        playing_ = has_message();
    }

    void pause() {
        anchor_ = position();
        playing_ = false;
        publisher_->drain();
    }

    void stop() {
        playing_ = false;
        seek(start_);
    }

    void seek_seconds(long double seconds) {
        seek(selected_start(reader_, seconds));
    }

    void rate(double speed) {
        anchor_ = position();
        started_ = Clock::now();
        options_.speed = speed;
    }

    void toggle_loop() {
        options_.loop = !options_.loop;
        std::cerr << "loop " << (options_.loop ? "on" : "off") << '\n';
    }

    void status() const {
        const auto first = selected_start(reader_, 0);
        std::cerr << (playing_ ? "playing" : "paused")
                  << " position=" << static_cast<double>((position() - first) / nanoseconds_per_second)
                  << "s rate=" << options_.speed << " published=" << publisher_->published_count() << '\n';
    }

    void publish_due() {
        if (!playing_) {
            return;
        }
        if (has_message() && position() >= (*iterator_)->message.logTime) {
            publisher_->publish(**iterator_);
            ++*iterator_;
        }
        if (!has_message()) {
            publisher_->drain();
            if (options_.loop) {
                seek(start_);
            } else {
                anchor_ = reader_.statistics() ? reader_.statistics()->messageEndTime : position();
                playing_ = false;
            }
        }
    }

    int poll_timeout() const {
        if (!playing_ || !has_message()) {
            return 100;
        }
        const auto wait_ms = ((*iterator_)->message.logTime - position()) / options_.speed / 1'000'000;
        return static_cast<int>(std::clamp(std::ceil(wait_ms), 0.0L, 20.0L));
    }

private:
    long double position() const {
        if (!playing_) {
            return anchor_;
        }
        const auto elapsed = std::chrono::duration<long double, std::nano>(Clock::now() - started_).count();
        return anchor_ + elapsed * options_.speed;
    }

    bool has_message() const {
        return iterator_ && *iterator_ != *end_;
    }

    void seek(mcap::Timestamp target) {
        if (publisher_) {
            publisher_->discard_pending();
        }
        iterator_.reset();
        end_.reset();
        view_.reset();
        read_options_.startTime = target;
        view_.emplace(reader_.readMessages(check_status, read_options_));
        iterator_.emplace(view_->begin());
        end_.emplace(view_->end());
        anchor_ = target;
        started_ = Clock::now();
    }

    ReplayOptions options_;
    mcap::McapReader reader_;
    mcap::ReadMessageOptions read_options_;
    std::optional<mcap::LinearMessageView> view_;
    std::optional<mcap::LinearMessageView::Iterator> iterator_;
    std::optional<mcap::LinearMessageView::Iterator> end_;
    std::unique_ptr<Publisher> publisher_;
    mcap::Timestamp start_ = 0;
    long double anchor_ = 0;
    Clock::time_point started_{};
    bool playing_ = false;
};

bool command(Session& session, const std::string& path, const std::string& line) {
    std::istringstream input(line);
    std::string name;
    if (!(input >> name)) {
        return true;
    }
    std::ranges::transform(name, name.begin(), [](unsigned char character) { return std::tolower(character); });
    try {
        if (name == "quit" || name == "q") {
            return false;
        }
        if (name == "play" || name == "start") {
            session.play();
        } else if (name == "pause") {
            session.pause();
        } else if (name == "stop") {
            session.stop();
        } else if (name == "seek" || name == "rate") {
            std::string value, extra;
            if (!(input >> value) || input >> extra) {
                throw std::invalid_argument(name + " expects one number");
            }
            const auto number = parse_number(value, name == "seek", name);
            if (name == "seek") {
                session.seek_seconds(number);
            } else {
                session.rate(static_cast<double>(number));
            }
        } else if (name == "loop") {
            session.toggle_loop();
        } else if (name == "info") {
            inspect(path);
        } else if (name == "status") {
            session.status();
        } else if (name == "help" || name == "h") {
            std::cerr << "play / start | pause | stop | seek SECONDS | rate N | loop | info | status | help | quit\n";
        } else {
            throw std::invalid_argument("unknown command " + name);
        }
    } catch (const std::invalid_argument& error) {
        std::cerr << error.what() << '\n';
    }
    return true;
}

}  // namespace

void interact(const std::string& path, ReplayOptions options) {
    Session session(path, std::move(options));
    const bool terminal = isatty(STDIN_FILENO);
    if (terminal) {
        std::cerr << "mcap> ";
    }
    std::string pending;
    while (!stopping()) {
        pollfd input{STDIN_FILENO, POLLIN, 0};
        const auto ready = poll(&input, 1, session.poll_timeout());
        if (ready < 0 && errno != EINTR) {
            throw std::system_error(errno, std::generic_category(), "poll interactive input");
        }
        if (ready > 0) {
            if (input.revents & (POLLERR | POLLNVAL)) {
                throw std::runtime_error("interactive input is unavailable");
            }
            char buffer[4096];
            const auto count = read(STDIN_FILENO, buffer, sizeof(buffer));
            if (count < 0 && errno != EINTR) {
                throw std::system_error(errno, std::generic_category(), "read interactive input");
            }
            if (count == 0) {
                return;
            }
            if (count > 0) {
                pending.append(buffer, static_cast<std::size_t>(count));
                std::size_t newline;
                while ((newline = pending.find('\n')) != std::string::npos) {
                    const auto line = pending.substr(0, newline);
                    pending.erase(0, newline + 1);
                    if (!command(session, path, line)) {
                        return;
                    }
                    if (terminal) {
                        std::cerr << "mcap> ";
                    }
                }
                if (pending.size() > 4096) {
                    throw std::invalid_argument("interactive command is too long");
                }
            }
        }
        session.publish_due();
    }
}

}  // namespace recordplayer
