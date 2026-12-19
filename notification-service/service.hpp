#pragma once
#include "notification-service/store.hpp"
#include <condition_variable>
#include <map>
#include <thread>

namespace lore::notifications {
class Service {
public:
    Service(Database db, EventBus &events);
    ~Service();
    void install();

private:
    struct Connection {
        drogon::ResponseStreamPtr stream;
        std::string time;
        std::string id;
        bool send(const Json::Value &value);
    };

    void deliver(const Event &event);
    Store store_;
    std::mutex mutex_;
    std::map<std::string, std::vector<Connection>> connections_;
    std::condition_variable_any wake_;
    std::jthread heartbeat_;
};
}
