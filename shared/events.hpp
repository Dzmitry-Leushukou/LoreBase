#pragma once
#include "shared/config.hpp"
#include "shared/database.hpp"
#include <json/json.h>
#include <amqp.h>
#include <atomic>
#include <functional>
#include <mutex>
#include <thread>

namespace lore {
struct Event {
    std::string id;
    std::string type;
    std::string time;
    std::string actor;
    std::string target;
    Json::Value data;
    Json::Value json() const;
    static Event parse(const std::string &body);
    static Event create(
        const std::string &type, const std::string &actor, const std::string &target,
        const Json::Value &data = Json::Value(Json::objectValue)
    );
};

class EventBus {
public:
    using Handler = std::function<void(const Transaction &, const Event &)>;
    using AfterCommit = std::function<void(const Event &)>;
    EventBus(Config config, Database db);
    ~EventBus();
    void publish(const Event &event);
    void enqueue(const Transaction &tx, const Event &event);
    void subscribe(
        const std::string &queue, const std::string &pattern, Handler handler, AfterCommit afterCommit = {}
    );
    void stop();

private:
    amqp_connection_state_t connect();
    Config config_;
    Database db_;
    amqp_connection_state_t publisher_ = nullptr;
    std::mutex mutex_;
    std::atomic<bool> running_{true};
    std::vector<std::thread> workers_;
};
}
