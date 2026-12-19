#pragma once
#include "shared/api.hpp"
#include <optional>

namespace lore::users {
struct User {
    std::string id;
    std::string login;
    std::string password;
    std::string role;
    bool banned;
    std::string avatar;
    Json::Value json() const;
};

class Store {
public:
    explicit Store(Database db);
    void bootstrap(const std::string &login, const std::string &password);
    User create(const std::string &login, const std::string &hash);
    std::optional<User> byLogin(const std::string &login) const;
    User byId(const std::string &id) const;
    Json::Value list(const std::string &query, const std::string &after, int limit) const;
    Json::Value permissions(const std::string &role) const;
    User profile(
        const std::string &id, const std::string &login, const std::string &hash, const std::string &avatar
    );
    User role(const Identity &actor, const std::string &target, const std::string &role);
    User ban(const Identity &actor, const std::string &target, bool banned);
    void record(const Transaction &tx, const Event &event);
    Json::Value audit(const Identity &actor, const std::string &before, int limit) const;
    size_t retainAudit();

private:
    Database db_;
};
}
