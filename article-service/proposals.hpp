#pragma once
#include "shared/api.hpp"
#include "shared/storage.hpp"

namespace lore::articles {
class Proposals {
public:
    Proposals(Database db, EventBus &events);
    Json::Value create(const Identity &actor, const Json::Value &input);
    Json::Value get(const Identity &actor, const std::string &id) const;
    Json::Value next(const Identity &actor);
    Json::Value decide(const Identity &actor, const std::string &id, bool approve, const Json::Value &input);
    Json::Value upload(const Identity &actor, const std::string &id, const Json::Value &input);
    Json::Value own(const Identity &actor, const std::string &before, int limit) const;
    void cleanup();

private:
    Json::Value read(const Database &db, const std::string &id) const;
    Json::Value images(const Database &db, const std::string &id) const;
    void emit(const std::string &type, const Identity &actor, const Json::Value &proposal);
    Database db_;
    EventBus &events_;
    Storage storage_;
};
}
