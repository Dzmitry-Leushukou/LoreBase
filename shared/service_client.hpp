#pragma once
#include "shared/api.hpp"

namespace lore {
Json::Value serviceGet(const std::string &service, const std::string &path);
void requireIdentifier(const std::string &value);
int queryLimit(const Request &request, int fallback = 20, int maximum = 100);
}
