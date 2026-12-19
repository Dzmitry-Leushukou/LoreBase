#pragma once
#include "shared/api.hpp"

namespace lore {
std::string randomToken();
std::string sha256(const std::string &value);
std::string hmac(const std::string &key, const std::string &value);
std::string hex(const std::string &value);
std::string uriEncode(const std::string &value, bool preserveSlash = false);
std::string passwordHash(const std::string &password);
bool passwordMatches(const std::string &password, const std::string &encoded);
std::string issueAccessToken(const Identity &identity);
Identity verifyAccessToken(const std::string &token);
std::string imageFormat(const std::string &content);
}
