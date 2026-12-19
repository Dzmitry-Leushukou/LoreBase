#include "user-service/service.hpp"
#include <regex>

namespace lore::users {
namespace {
void validateLogin(const std::string &login) {
    ensure(
        std::regex_match(login, std::regex("[A-Za-z0-9_]{3,40}")), 400,
        "login_requires_3_to_40_letters_digits_or_underscores"
    );
}

void validatePassword(const std::string &password) {
    ensure(password.size() >= 10 && password.size() <= 1024, 400, "password_requires_10_to_1024_characters");
}

std::string requiredText(const Json::Value &body, const std::string &field) {
    ensure(body[field].isString() && !body[field].asString().empty(), 400, field + "_required");
    return body[field].asString();
}
}

Service::Service(Store store, EventBus &events) : store_(std::move(store)), events_(events) {}

Json::Value Service::tokens(const User &user, const std::string &refresh, int epoch) {
    Identity principal{user.id, user.role, store_.permissions(user.role), epoch};
    Json::Value result;
    result["access_token"] = issueAccessToken(principal);
    result["refresh_token"] = refresh;
    result["token_type"] = "Bearer";
    result["expires_in"] = 900;
    result["user"] = user.json();
    return result;
}

void Service::emit(
    const std::string &type, const Identity &actor, const std::string &target, Json::Value data
) {
    data["actor_role"] = actor.role;
    events_.publish(Event::create(type, actor.id, target, data));
}

void Service::install() {
    auto login = env("SUPERADMIN_LOGIN");
    auto password = env("SUPERADMIN_PASSWORD");
    validateLogin(login);
    validatePassword(password);
    store_.bootstrap(login, password);
    events_.subscribe("lore.user.audit", "#", [this](const Transaction &tx, const Event &event) {
        store_.record(tx, event);
    });
    store_.retainAudit();
    drogon::app().getLoop()->runEvery(86400, [this] {
        try {
            store_.retainAudit();
        } catch (const std::exception &error) {
            log("error", "audit_retention_failed", error.what());
        }
    });
    apiRoute("/auth/.*", {drogon::Post}, [this](const Request &request) { return authentication(request); });
    apiRoute(
        "/(?:users(?:/.*)?|audit)", {drogon::Get, drogon::Post, drogon::Patch, drogon::Put, drogon::Delete},
        [this](const Request &request) { return accounts(request); }
    );
}

drogon::HttpResponsePtr Service::authentication(const Request &request) {
    auto body = requestBody(request);
    auto path = request->path();
    if (path == "/auth/register") {
        auto login = requiredText(body, "login");
        auto password = requiredText(body, "password");
        validateLogin(login);
        validatePassword(password);
        auto user = store_.create(login, passwordHash(password));
        emit("user.registered", {user.id, user.role}, user.id);
        return jsonResponse(user.json(), 201);
    }
    if (path == "/auth/login") {
        auto login = requiredText(body, "login");
        auto password = requiredText(body, "password");
        ensure(login.size() <= 40 && password.size() <= 1024, 401, "invalid_credentials");
        auto user = store_.byLogin(login);
        static const auto dummy = passwordHash("dummy-authentication-password");
        auto correct = passwordMatches(password, user ? user->password : dummy);
        ensure(user && correct, 401, "invalid_credentials");
        ensure(!user->banned && !sessions_.banned(user->id), 403, "user_banned");
        auto refresh = drogon::utils::secureRandomString(64);
        auto epoch = sessions_.create(user->id, refresh);
        ensure(epoch >= 0, 403, "user_banned");
        emit("user.logged_in", {user->id, user->role}, user->id);
        return jsonResponse(tokens(*user, refresh, epoch));
    }
    if (path == "/auth/refresh") {
        auto old = requiredText(body, "refresh_token");
        ensure(old.size() <= 256, 401, "invalid_refresh_token");
        auto refresh = drogon::utils::secureRandomString(64);
        auto [id, epoch] = sessions_.rotate(old, refresh);
        auto user = store_.byId(id);
        ensure(!user.banned, 403, "user_banned");
        return jsonResponse(tokens(user, refresh, epoch));
    }
    if (path == "/auth/logout") {
        auto actor = identity(request);
        sessions_.logout(actor.id, requiredText(body, "refresh_token"));
        emit("user.logged_out", actor, actor.id);
        Json::Value result;
        result["ok"] = true;
        return jsonResponse(result);
    }
    throw ApiError(404, "endpoint_not_found");
}

drogon::HttpResponsePtr Service::accounts(const Request &request) {
    auto parts = pathParts(request->path());
    auto method = request->method();
    if (parts.size() == 2 && parts[0] == "users" && parts[1] != "me" && method == drogon::Get)
        return jsonResponse(store_.byId(parts[1]).json());
    auto actor = identity(request);
    if (request->path() == "/audit" && method == drogon::Get) {
        ensure(actor.permits("audit.read"), 403, "permission_denied");
        int limit = 50;
        auto value = request->getParameter("limit");
        if (!value.empty()) {
            ensure(std::regex_match(value, std::regex("[0-9]{1,3}")), 400, "invalid_limit");
            limit = std::stoi(value);
        }
        ensure(limit >= 1 && limit <= 100, 400, "invalid_limit");
        auto before = request->getParameter("before");
        ensure(
            before.empty() || std::regex_match(before, std::regex("[A-Fa-f0-9-]{36}")), 400, "invalid_cursor"
        );
        return jsonResponse(store_.audit(actor, before, limit));
    }
    if (request->path() == "/users" && method == drogon::Get) {
        ensure(actor.permits("users.ban") || actor.permits("roles.manage"), 403, "permission_denied");
        int limit = 50;
        auto value = request->getParameter("limit");
        if (!value.empty()) {
            ensure(std::regex_match(value, std::regex("[0-9]{1,3}")), 400, "invalid_limit");
            limit = std::stoi(value);
        }
        ensure(limit >= 1 && limit <= 100, 400, "invalid_limit");
        auto query = request->getParameter("q"), after = request->getParameter("after");
        ensure(query.size() <= 40 && after.size() <= 40, 400, "invalid_user_query");
        return jsonResponse(store_.list(query, after, limit));
    }
    if (request->path() == "/users/me" && method == drogon::Get)
        return jsonResponse(store_.byId(actor.id).json());
    if (request->path() == "/users/me/edits" && method == drogon::Get) {
        auto upstream = drogon::HttpRequest::newHttpRequest();
        upstream->setPath("/internal/edits");
        for (auto key : {"before", "limit"})
            if (!request->getParameter(key).empty())
                upstream->setParameter(key, request->getParameter(key));
        upstream->addHeader("X-User-Id", actor.id);
        upstream->addHeader("X-User-Role", actor.role);
        upstream->addHeader("X-User-Permissions", compactJson(actor.permissions));
        thread_local auto client =
            drogon::HttpClient::newHttpClient(env("ARTICLE_SERVICE_URL", "http://article-service:8080"));
        auto [status, response] = client->sendRequest(upstream, 15);
        ensure(status == drogon::ReqResult::Ok && response, 503, "article_service_unavailable");
        return response;
    }
    if (request->path() == "/users/me" && method == drogon::Patch) {
        ensure(actor.permits("profile.manage"), 403, "permission_denied");
        auto body = requestBody(request);
        auto user = store_.byId(actor.id);
        auto login = body.isMember("login") ? requiredText(body, "login") : user.login;
        validateLogin(login);
        std::string hash;
        if (body.isMember("password")) {
            auto old = requiredText(body, "current_password");
            ensure(
                old.size() <= 1024 && passwordMatches(old, user.password), 403, "current_password_incorrect"
            );
            auto password = requiredText(body, "password");
            validatePassword(password);
            hash = passwordHash(password);
        }
        auto avatar = user.avatar;
        if (body.isMember("avatar_key")) {
            auto key = requiredText(body, "avatar_key");
            auto prefix = "public/avatars/" + actor.id + "/";
            ensure(
                key.starts_with(prefix) &&
                    std::regex_match(
                        key.substr(prefix.size()), std::regex("[A-Fa-f0-9-]{36}\\.(png|jpeg|webp)")
                    ),
                403, "avatar_not_owned"
            );
            auto content = storage_.download(key);
            auto format = imageFormat(content);
            ensure(
                !format.empty() && key.ends_with("." + format) &&
                    content.size() <= static_cast<size_t>(envInt("AVATAR_MAX_BYTES", 20971520)),
                400, "invalid_avatar_content"
            );
            avatar = storage_.publicUrl(key);
        }
        auto updated = store_.profile(actor.id, login, hash, avatar);
        if (!hash.empty()) {
            sessions_.revoke(actor.id);
            emit("user.password_changed", actor, actor.id);
        }
        if (hash.empty() || login != user.login || avatar != user.avatar)
            emit("user.profile_changed", actor, actor.id);
        auto result = updated.json();
        result["reauthenticate"] = !hash.empty();
        return jsonResponse(result);
    }
    if (request->path() == "/users/me/avatar" && method == drogon::Post) {
        ensure(actor.permits("profile.manage"), 403, "permission_denied");
        auto body = requestBody(request);
        ensure(
            body["size"].isUInt64() && body["size"].asUInt64() > 0 &&
                body["size"].asUInt64() <= static_cast<Json::UInt64>(envInt("AVATAR_MAX_BYTES", 20971520)),
            400, "invalid_avatar_size"
        );
        auto format = requiredText(body, "format");
        ensure(format == "png" || format == "jpeg" || format == "webp", 400, "unsupported_image_format");
        auto key = "public/avatars/" + actor.id + "/" + drogon::utils::getUuid() + "." + format;
        return jsonResponse(storage_.upload(key, body["size"].asUInt64(), format));
    }
    if (parts.size() == 3 && parts[0] == "users" && parts[2] == "role" && method == drogon::Put) {
        ensure(actor.permits("roles.manage"), 403, "permission_denied");
        auto body = requestBody(request);
        auto role = requiredText(body, "role");
        auto user = store_.role(actor, parts[1], role);
        Json::Value data;
        data["role"] = role;
        emit("user.role_changed", actor, user.id, data);
        return jsonResponse(user.json());
    }
    if (parts.size() == 3 && parts[0] == "users" && parts[2] == "ban" &&
        (method == drogon::Post || method == drogon::Delete)) {
        ensure(actor.permits("users.ban"), 403, "permission_denied");
        bool banned = method == drogon::Post;
        auto user = store_.ban(actor, parts[1], banned);
        if (banned)
            sessions_.revoke(user.id, true);
        else
            sessions_.unban(user.id);
        Json::Value data;
        data["recipient"] = user.id;
        emit(banned ? "user.banned" : "user.unbanned", actor, user.id, data);
        return jsonResponse(user.json());
    }
    throw ApiError(404, "endpoint_not_found");
}
}
