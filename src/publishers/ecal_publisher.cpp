#include "core/player.h"
#include "io/fragment_protocol.h"
#include "utils/topic_queue.h"
#include "publishers/base_publisher.h"

#include <ecal/ecal.h>
#ifdef RECORDPLAYER_ECAL6
#include <ecal/config.h>
#include <ecal/pubsub/publisher.h>
#else
#include <ecal/ecal_publisher.h>
#endif

#include <algorithm>
#include <chrono>
#include <map>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>

namespace recordplayer {
namespace {

eCAL::SDataTypeInformation data_type(const mcap::Channel& channel, const mcap::SchemaPtr& schema) {
    eCAL::SDataTypeInformation type;
    type.encoding = channel.messageEncoding == "protobuf" ? "proto" : channel.messageEncoding;
    if (schema) {
        type.name = schema->name;
        if (!schema->data.empty()) {
            type.descriptor.assign(reinterpret_cast<const char*>(schema->data.data()), schema->data.size());
        }
    }
    return type;
}

bool send(eCAL::CPublisher& publisher, std::span<const std::byte> payload) {
#ifdef RECORDPLAYER_ECAL6
    return publisher.Send(payload.data(), payload.size());
#else
    return publisher.Send(payload.data(), payload.size()) == payload.size();
#endif
}

std::unique_ptr<eCAL::CPublisher> make_fragment_publisher(const std::string& name) {
#ifdef RECORDPLAYER_ECAL6
    auto config = eCAL::GetPublisherConfiguration();
    config.layer.shm.acknowledge_timeout_ms = 100;
    config.layer.shm.memfile_buffer_count = 8;
    return std::make_unique<eCAL::CPublisher>(name, eCAL::SDataTypeInformation{}, config);
#else
    auto publisher = std::make_unique<eCAL::CPublisher>(name);
    if (!publisher->IsCreated()) {
        throw std::runtime_error("cannot create eCAL fragment publisher for " + name);
    }
    publisher->ShmSetAcknowledgeTimeout(100);
    publisher->ShmSetBufferCount(8);
    return publisher;
#endif
}

class EcalPublisher final : public Publisher {
public:
    explicit EcalPublisher(ReplayOptions options) : options_(std::move(options)) {
#ifdef RECORDPLAYER_ECAL6
        const bool initialized = eCAL::Initialize(options_.ecal_unit_name);
#else
        const bool initialized = eCAL::Initialize(0, nullptr, options_.ecal_unit_name.c_str()) >= 0;
#endif
        if (!initialized) {
            throw std::runtime_error("cannot initialize eCAL");
        }
    }

    ~EcalPublisher() override {
        publishers_.clear();
        eCAL::Finalize();
    }

    void prepare(const mcap::McapReader& reader) override {
        if (options_.fragments != FragmentMode::disabled) {
            std::set<std::string> names;
            for (const auto& [id, channel] : reader.channels()) {
                if (matches_topic(options_, channel->topic)) {
                    names.insert(channel->topic);
                }
            }
            for (const auto& name : names) {
                if (names.contains(name + "/chunked")) {
                    throw std::runtime_error("a selected recording topic conflicts with the fragment topic " +
                                             name + "/chunked");
                }
            }
        }
        for (const auto& [id, channel] : reader.channels()) {
            if (matches_topic(options_, channel->topic)) {
                publisher_for(*channel, reader.schema(channel->schemaId));
            }
        }

        // Discovery is asynchronous. Give existing subscribers time to observe the new topics.
        using namespace std::chrono_literals;
        const auto deadline = std::chrono::steady_clock::now() + 2s;
        while (std::chrono::steady_clock::now() < deadline &&
               std::ranges::any_of(publishers_, [](const auto& entry) {
                   const auto& topic = entry.second;
                   return topic.publisher->GetSubscriberCount() == 0 &&
                       (!topic.fragment_publisher || topic.fragment_publisher->GetSubscriberCount() == 0);
               })) {
            std::this_thread::sleep_for(20ms);
        }
    }

    void publish(const mcap::MessageView& view) override {
        auto& topic = publisher_for(*view.channel, view.schema);
        const std::span<const std::byte> payload(view.message.data, view.message.dataSize);
        if (topic.queue) {
            topic.queue->submit(payload);
        } else {
            deliver(topic, view.channel->topic, payload);
        }
    }

    void drain() override {
        for (auto& [name, topic] : publishers_) {
            if (topic.queue) {
                topic.queue->drain();
            }
        }
    }

    void discard_pending() override {
        for (auto& [name, topic] : publishers_) {
            if (topic.queue) {
                topic.queue->discard();
            }
        }
    }

private:
    struct Topic {
        eCAL::SDataTypeInformation type;
        std::unique_ptr<eCAL::CPublisher> publisher;
        std::unique_ptr<eCAL::CPublisher> fragment_publisher;
        std::unique_ptr<TopicQueue> queue;
    };

    void deliver(Topic& topic, const std::string& name, std::span<const std::byte> payload) {
        const bool fragmentable = topic.fragment_publisher && payload.size() > fragment_payload_size;
        const bool force = fragmentable && options_.fragments == FragmentMode::force;
        if (!force && send(*topic.publisher, payload)) {
            count_published();
            return;
        }
        if (!fragmentable) {
            throw std::runtime_error("eCAL could not send the complete message on " + name);
        }

        if (payload.size() > fragment_max_message_size) {
            throw std::runtime_error("eCAL fragment size limit exceeded on " + name);
        }
        const auto count = (payload.size() + fragment_payload_size - 1) / fragment_payload_size;
        for (std::uint32_t index = 0; index < count; ++index) {
            const auto packet = encode_fragment(payload, index);
            if (!send(*topic.fragment_publisher, packet)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                if (!send(*topic.fragment_publisher, packet)) {
                    throw std::runtime_error("eCAL fragment delivery failed on " + name + "/chunked");
                }
            }
        }
        count_published();
    }

    Topic& publisher_for(const mcap::Channel& channel, const mcap::SchemaPtr& schema) {
        if (const auto found = channels_.find(channel.id); found != channels_.end()) {
            return *found->second;
        }

        const auto name = options_.topic_prefix + channel.topic;
        const auto type = data_type(channel, schema);
        auto found = publishers_.find(name);
        if (found == publishers_.end()) {
            auto publisher = std::make_unique<eCAL::CPublisher>(name, type);
#ifndef RECORDPLAYER_ECAL6
            if (!publisher->IsCreated()) {
                throw std::runtime_error("cannot create eCAL publisher for " + name);
            }
#endif
            auto fragments = options_.fragments != FragmentMode::disabled ?
                make_fragment_publisher(name + "/chunked") : nullptr;
            found = publishers_.emplace(name, Topic{type, std::move(publisher), std::move(fragments), {}}).first;
            if (options_.ecal_queue_depth) {
                auto& topic = found->second;
                topic.queue = std::make_unique<TopicQueue>(options_.ecal_queue_depth,
                    [this, &topic, source = channel.topic](auto payload) { deliver(topic, source, payload); });
            }
        } else if (found->second.type.name != type.name ||
                   found->second.type.encoding != type.encoding ||
                   found->second.type.descriptor != type.descriptor) {
            throw std::runtime_error("conflicting channel schemas for eCAL topic " + name);
        }
        auto& topic = found->second;
        channels_.emplace(channel.id, &topic);
        return topic;
    }

    ReplayOptions options_;
    std::map<std::string, Topic> publishers_;
    std::map<mcap::ChannelId, Topic*> channels_;
};

}  // namespace

std::unique_ptr<Publisher> make_ecal_publisher(const ReplayOptions& options) {
    return std::make_unique<EcalPublisher>(options);
}

}  // namespace recordplayer
