#include "recording.h"

#include <ecal/ecal.h>
#include <ecal/ecal_publisher.h>

#include <algorithm>
#include <chrono>
#include <map>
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

class EcalPublisher final : public Publisher {
public:
    explicit EcalPublisher(ReplayOptions options) : options_(std::move(options)) {
        if (eCAL::Initialize(0, nullptr, "mcap-player") < 0) {
            throw std::runtime_error("cannot initialize eCAL");
        }
    }

    ~EcalPublisher() override {
        publishers_.clear();
        eCAL::Finalize();
    }

    void prepare(const mcap::McapReader& reader) override {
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
                   return entry.second.publisher->GetSubscriberCount() == 0;
               })) {
            std::this_thread::sleep_for(20ms);
        }
    }

    void publish(const mcap::MessageView& view) override {
        auto& publisher = publisher_for(*view.channel, view.schema);
        const auto sent = publisher.Send(view.message.data, view.message.dataSize);
        if (sent != view.message.dataSize) {
            throw std::runtime_error("eCAL could not send the complete message on " + view.channel->topic);
        }
    }

private:
    struct Topic {
        eCAL::SDataTypeInformation type;
        std::unique_ptr<eCAL::CPublisher> publisher;
    };

    eCAL::CPublisher& publisher_for(const mcap::Channel& channel, const mcap::SchemaPtr& schema) {
        if (const auto found = channels_.find(channel.id); found != channels_.end()) {
            return *found->second;
        }

        const auto name = options_.topic_prefix + channel.topic;
        const auto type = data_type(channel, schema);
        auto found = publishers_.find(name);
        if (found == publishers_.end()) {
            auto publisher = std::make_unique<eCAL::CPublisher>(name, type);
            if (!publisher->IsCreated()) {
                throw std::runtime_error("cannot create eCAL publisher for " + name);
            }
            found = publishers_.emplace(name, Topic{type, std::move(publisher)}).first;
        } else if (found->second.type.name != type.name ||
                   found->second.type.encoding != type.encoding ||
                   found->second.type.descriptor != type.descriptor) {
            throw std::runtime_error("conflicting channel schemas for eCAL topic " + name);
        }
        auto* publisher = found->second.publisher.get();
        channels_.emplace(channel.id, publisher);
        return *publisher;
    }

    ReplayOptions options_;
    std::map<std::string, Topic> publishers_;
    std::map<mcap::ChannelId, eCAL::CPublisher*> channels_;
};

}  // namespace

std::unique_ptr<Publisher> make_ecal_publisher(const ReplayOptions& options) {
    return std::make_unique<EcalPublisher>(options);
}

}  // namespace recordplayer
