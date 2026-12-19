#include "shared/api.hpp"
#include <sstream>

namespace lore {
void ensure(bool condition, int status, const std::string &message) {
    if (!condition)
        throw ApiError(status, message);
}

Json::Value parseJson(const std::string &text) {
    Json::Value value;
    Json::CharReaderBuilder builder;
    builder["failIfExtra"] = true;
    auto reader = std::unique_ptr<Json::CharReader>(builder.newCharReader());
    std::string error;
    ensure(reader->parse(text.data(), text.data() + text.size(), &value, &error), 400, "invalid_json");
    return value;
}

std::string compactJson(const Json::Value &value) {
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    return Json::writeString(builder, value);
}

Json::Value requestBody(const Request &request) {
    auto value = parseJson(std::string(request->body()));
    ensure(value.isObject(), 400, "json_object_required");
    return value;
}

Json::Value errorBody(const std::string &message) {
    Json::Value error;
    error["error"] = message;
    return error;
}

void apiRoute(
    const std::string &pattern, const std::vector<drogon::internal::HttpConstraint> &methods,
    ApiHandler handler
) {
    drogon::app().registerHandlerViaRegex(
        pattern,
        [handler = std::move(handler)](const Request &request, Reply &&reply) {
            try {
                reply(handler(request));
            } catch (const ApiError &error) {
                reply(jsonResponse(errorBody(error.what()), error.status));
            } catch (const drogon::orm::DrogonDbException &error) {
                log("error", "database_request_failed", error.base().what());
                reply(jsonResponse(errorBody("database_request_failed"), 503));
            } catch (const std::exception &error) {
                log("error", "request_failed", error.what());
                reply(jsonResponse(errorBody("service_unavailable"), 503));
            }
        },
        methods
    );
}

int roleRank(const std::string &role) {
    if (role == "user")
        return 1;
    if (role == "moderator")
        return 2;
    if (role == "admin")
        return 3;
    if (role == "superadmin")
        return 4;
    return 0;
}

bool Identity::permits(const std::string &permission) const {
    for (const auto &value : permissions)
        if (value.isString() && value.asString() == permission)
            return true;
    return false;
}

Identity identity(const Request &request) {
    Identity actor;
    actor.id = request->getHeader("x-user-id");
    actor.role = request->getHeader("x-user-role");
    ensure(!actor.id.empty() && roleRank(actor.role) > 0, 401, "authentication_required");
    actor.permissions = parseJson(request->getHeader("x-user-permissions"));
    ensure(actor.permissions.isArray(), 401, "invalid_identity");
    return actor;
}

std::vector<std::string> pathParts(const std::string &path) {
    std::istringstream stream(path);
    std::vector<std::string> parts;
    std::string part;
    while (std::getline(stream, part, '/'))
        if (!part.empty())
            parts.push_back(part);
    return parts;
}
}
