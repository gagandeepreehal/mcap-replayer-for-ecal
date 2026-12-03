#include <ecal/ecal.h>
#include <ecal/ecal_subscriber.h>

#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2 || eCAL::Initialize(0, nullptr, "recordplayer-test-subscriber") < 0) {
        return 2;
    }

    int status = 1;
    {
        std::mutex mutex;
        std::condition_variable received;
        std::string message;
        eCAL::CSubscriber subscriber{argv[1]};
        subscriber.AddReceiveCallback([&](const char*, const eCAL::SReceiveCallbackData* sample) {
            if (sample->size > 0) {
                std::lock_guard lock{mutex};
                message.assign(static_cast<const char*>(sample->buf), sample->size);
                received.notify_one();
            }
        });
        std::unique_lock lock{mutex};
        if (received.wait_for(lock, std::chrono::seconds(6), [&] { return !message.empty(); })) {
            std::cout << message << '\n';
            status = 0;
        }
    }
    eCAL::Finalize();
    return status;
}
