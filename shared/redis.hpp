#pragma once
#include "shared/api.hpp"
namespace lore {
class Redis {
  public:
    Json::Value command(const std::vector<std::string> &arguments) const;
};
class Sessions {
  public:
    explicit Sessions(Redis redis = {});
    int create(const std::string &user, const std::string &token);
    std::pair<std::string, int> rotate(const std::string &oldToken, const std::string &newToken);
    void logout(const std::string &user, const std::string &token);
    void revoke(const std::string &user, bool ban = false);
    void unban(const std::string &user);
    bool banned(const std::string &user) const;
    bool current(const Identity &identity) const;
  private:
    Redis redis_;
};
}
