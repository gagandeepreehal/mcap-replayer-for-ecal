#include "io/fragment_protocol.h"

#include <ecal/ecal.h>
#ifdef RECORDPLAYER_ECAL6
#include <ecal/pubsub/subscriber.h>
#else
#include <ecal/ecal_subscriber.h>
#endif

#include <chrono>
#include <condition_variable>
#include <fstream>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>

namespace {

std::vector<std::byte> receive(const std::string& topic) {
    recordplayer::FragmentAssembler assembler;
    std::optional<std::vector<std::byte>> completed;
    std::mutex mutex;
    std::condition_variable received;
    eCAL::CSubscriber subscriber(topic + "/chunked");
    const auto callback = [&](const void* buffer, std::size_t size) {
        if (!buffer || !size) {
            return;
        }
        std::lock_guard lock(mutex);
        if (!completed) {
            completed = assembler.receive({static_cast<const std::byte*>(buffer), size});
            if (completed) {
                received.notify_one();
            }
        }
    };
#ifdef RECORDPLAYER_ECAL6
    subscriber.SetReceiveCallback([&](const auto&, const auto&, const eCAL::SReceiveCallbackData& data) {
        callback(data.buffer, data.buffer_size);
    });
#else
    subscriber.AddReceiveCallback([&](const char*, const eCAL::SReceiveCallbackData* data) {
        callback(data->buf, data->size);
    });
#endif
    std::unique_lock lock(mutex);
    if (!received.wait_for(lock, std::chrono::seconds(8), [&] { return completed.has_value(); })) {
        throw std::runtime_error("timed out waiting for a complete message on " + topic + "/chunked");
    }
    return std::move(*completed);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: mcap-fragment-receiver TOPIC OUTPUT\n";
        return 2;
    }
#ifdef RECORDPLAYER_ECAL6
    const bool initialized = eCAL::Initialize("mcap-fragment-receiver");
#else
    const bool initialized = eCAL::Initialize(0, nullptr, "mcap-fragment-receiver") >= 0;
#endif
    if (!initialized) {
        std::cerr << "cannot initialize eCAL\n";
        return 1;
    }
    int status = 0;
    try {
        const auto message = receive(argv[1]);
        std::ofstream output(argv[2], std::ios::binary);
        output.write(reinterpret_cast<const char*>(message.data()), message.size());
        output.close();
        if (!output) {
            throw std::runtime_error("cannot write assembled message");
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        status = 1;
    }
    eCAL::Finalize();
    return status;
}
