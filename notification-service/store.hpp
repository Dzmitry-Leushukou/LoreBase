#pragma once
#include "shared/api.hpp"

namespace lore::notifications {
class Store {
public:
    explicit Store(Database db);
    void receive(const Transaction &tx, const Event &event);
    Json::Value byEvent(const std::string &id) const;
    Json::Value list(const std::string &recipient, const std::string &before, int limit) const;
    Json::Value replay(const std::string &recipient, const std::string &after) const;
    void validateCursor(const std::string &recipient, const std::string &id) const;
    void change(const std::string &recipient, const std::string &id, bool remove);

private:
    Json::Value read(const drogon::orm::Row &row) const;
    Database db_;
};
}
