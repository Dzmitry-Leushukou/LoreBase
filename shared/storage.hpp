#pragma once
#include "shared/security.hpp"
namespace lore {
class Storage {
  public:
    Json::Value upload(const std::string &key, size_t size, const std::string &format) const;
    std::string publicUrl(const std::string &key) const;
    std::string download(const std::string &key) const;
    std::string signedUrl(const std::string &method, const std::string &key, bool external = false, const std::map<std::string, std::string> &headers = {}) const;
};
}
