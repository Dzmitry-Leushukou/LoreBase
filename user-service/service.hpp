#pragma once
#include "user-service/store.hpp"
#include "shared/redis.hpp"
#include "shared/storage.hpp"

namespace lore::users {
class Service {
public:
    Service(Store store, EventBus &events);
    void install();

private:
    Json::Value tokens(const User &user, const std::string &refresh, int epoch);
    void emit(
        const std::string &type, const Identity &actor, const std::string &target,
        Json::Value data = Json::Value(Json::objectValue)
    );
    drogon::HttpResponsePtr authentication(const Request &request);
    drogon::HttpResponsePtr accounts(const Request &request);
    Store store_;
    EventBus &events_;
    Sessions sessions_;
    Storage storage_;
};
}
