#include <ecal/ecal.h>
#ifdef RECORDPLAYER_ECAL6
#include <ecal/pubsub/subscriber.h>
#else
#include <ecal/ecal_subscriber.h>
#endif

#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) {
        return 2;
    }
#ifdef RECORDPLAYER_ECAL6
    const bool initialized = eCAL::Initialize("recordplayer-test-subscriber");
#else
    const bool initialized = eCAL::Initialize(0, nullptr, "recordplayer-test-subscriber") >= 0;
#endif
    if (!initialized) {
        return 2;
    }

    int status = 1;
    {
        std::mutex mutex;
        std::condition_variable received;
        std::string message;
        eCAL::CSubscriber subscriber{argv[1]};
        const auto receive = [&](const void* buffer, std::size_t size) {
            if (size > 0) {
                std::lock_guard lock{mutex};
                message.assign(static_cast<const char*>(buffer), size);
                received.notify_one();
            }
        };
#ifdef RECORDPLAYER_ECAL6
        subscriber.SetReceiveCallback([&](const auto&, const auto&, const eCAL::SReceiveCallbackData& sample) {
            receive(sample.buffer, sample.buffer_size);
        });
#else
        subscriber.AddReceiveCallback([&](const char*, const eCAL::SReceiveCallbackData* sample) {
            receive(sample->buf, sample->size);
        });
#endif
        std::unique_lock lock{mutex};
        if (received.wait_for(lock, std::chrono::seconds(6), [&] { return !message.empty(); })) {
            std::cout << message << '\n';
            status = 0;
        }
    }
    eCAL::Finalize();
    return status;
}
