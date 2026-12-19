#include "shared/service_client.hpp"
#include <algorithm>
#include <regex>

namespace lore {
void requireIdentifier(const std::string &value) {
    ensure(
        std::regex_match(
            value, std::regex("[a-fA-F0-9]{8}-[a-fA-F0-9]{4}-[a-fA-F0-9]{4}-[a-fA-F0-9]{4}-[a-fA-F0-9]{12}")
        ),
        400, "invalid_identifier"
    );
}

int queryLimit(const Request &request, int fallback, int maximum) {
    auto value = request->getParameter("limit");
    if (value.empty())
        return fallback;
    ensure(std::regex_match(value, std::regex("[0-9]{1,3}")), 400, "invalid_limit");
    auto result = std::stoi(value);
    ensure(result > 0 && result <= maximum, 400, "invalid_limit");
    return result;
}

Json::Value serviceGet(const std::string &service, const std::string &path) {
    auto name = service;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) {
        return ch == '-' ? '_' : std::toupper(ch);
    });
    auto endpoint = env(name + "_URL", "http://" + service + ":8080");
    thread_local std::map<std::string, drogon::HttpClientPtr> clients;
    auto &client = clients[endpoint];
    if (!client)
        client = drogon::HttpClient::newHttpClient(endpoint);
    auto request = drogon::HttpRequest::newHttpRequest();
    request->setPath(path);
    auto [status, response] = client->sendRequest(request, 10);
    ensure(status == drogon::ReqResult::Ok && response, 503, service + "_unavailable");
    if (response->statusCode() == drogon::k404NotFound)
        throw ApiError(404, "target_not_found");
    ensure(response->statusCode() == drogon::k200OK, 503, service + "_unavailable");
    return parseJson(std::string(response->body()));
}
}
