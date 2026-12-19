#pragma once
#include "shared/api.hpp"

namespace lore::reports {
class Store {
public:
    Store(Database db, EventBus &events);

private:
    Json::Value get(const Database &db, const std::string &id) const;

public:
    Json::Value create(const Identity &actor, const Json::Value &input);
    Json::Value own(const Identity &actor, const std::string &before, int limit) const;
    Json::Value next(const Identity &actor);
    Json::Value resolve(const Identity &actor, const std::string &id, const Json::Value &input);

private:
    void
    emit(const Transaction &tx, const std::string &type, const Identity &actor, const Json::Value &report);
    Database db_;
    EventBus &events_;
};
}
