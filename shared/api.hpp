#pragma once
#include "shared/http.hpp"
#include <stdexcept>

namespace lore {
struct ApiError : std::runtime_error {
    int status;

    ApiError(int status, const std::string &message) : std::runtime_error(message), status(status) {}
};

void ensure(bool condition, int status, const std::string &message);
Json::Value parseJson(const std::string &text);
std::string compactJson(const Json::Value &value);
Json::Value requestBody(const Request &request);
using ApiHandler = std::function<drogon::HttpResponsePtr(const Request &)>;
void apiRoute(
    const std::string &pattern, const std::vector<drogon::internal::HttpConstraint> &methods,
    ApiHandler handler
);

struct Identity {
    std::string id;
    std::string role;
    Json::Value permissions{Json::arrayValue};
    int epoch = 0;
    Json::Int64 expires = 0;
    bool permits(const std::string &permission) const;
};

int roleRank(const std::string &role);
Identity identity(const Request &request);
Json::Value errorBody(const std::string &message);
std::vector<std::string> pathParts(const std::string &path);
}
