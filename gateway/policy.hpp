#pragma once
#include "shared/redis.hpp"

namespace lore::gateway {
struct Route {
    std::string service;
    bool publicAccess = false;
    std::string permission;
    int minimumRole = 1;
};

Route resolve(const std::string &path, drogon::HttpMethod method);
Identity authenticate(const Request &request);
void authorize(const Route &route, const Identity &actor);
void rateLimit(const std::string &key);
void installProtections();
void decorate(const Request &request, const drogon::HttpResponsePtr &response);
std::string serviceEndpoint(const std::string &service);
}
