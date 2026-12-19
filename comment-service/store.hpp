#pragma once
#include "shared/api.hpp"

namespace lore::comments {
class Store {
public:
    Store(Database db, EventBus &events);
    Json::Value get(const std::string &id) const;
    Json::Value list(
        const std::string &translation, const std::string &parent, const std::string &after, int limit
    ) const;
    Json::Value create(
        const Identity &actor, const std::string &translation, const std::string &parent,
        const std::string &text, const Json::Value &target
    );
    Json::Value edit(const Identity &actor, const std::string &id, const std::string &text);
    void erase(const Identity &actor, const std::string &id);

private:
    Json::Value read(const drogon::orm::Row &row) const;
    Database db_;
    EventBus &events_;
};
}
