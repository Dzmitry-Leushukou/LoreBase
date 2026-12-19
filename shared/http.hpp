#pragma once
#include "shared/config.hpp"
#include "shared/database.hpp"
#include "shared/events.hpp"
#include <drogon/drogon.h>

namespace lore {
using Request = drogon::HttpRequestPtr;
using Reply = std::function<void(const drogon::HttpResponsePtr &)>;
drogon::HttpResponsePtr jsonResponse(const Json::Value &body, int status = 200);
void startService(const Config &config, const Database &db);
void installGatewayRoutes();
}
