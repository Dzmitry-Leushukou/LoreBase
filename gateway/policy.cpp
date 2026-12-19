#include "gateway/policy.hpp"
#include "shared/security.hpp"
#include <algorithm>
#include <ctime>
#include <regex>
#include <sstream>

namespace lore::gateway {
namespace {
struct Rule {
    drogon::HttpMethod method;
    std::regex pattern;
    Route route;
};

const std::vector<Rule> rules = {
    {drogon::Post, std::regex("/auth/(register|login|refresh)"), {"user-service", true}},
    {drogon::Post, std::regex("/auth/logout"), {"user-service"}},
    {drogon::Get, std::regex("/users"), {"user-service", false, "users.ban", 2}},
    {drogon::Get, std::regex("/users/me(?:/edits)?"), {"user-service"}},
    {drogon::Get, std::regex("/users/[A-Fa-f0-9-]{36}"), {"user-service", true}},
    {drogon::Patch, std::regex("/users/me"), {"user-service", false, "profile.manage"}},
    {drogon::Post, std::regex("/users/me/avatar"), {"user-service", false, "profile.manage"}},
    {drogon::Put, std::regex("/users/[A-Fa-f0-9-]{36}/role"), {"user-service", false, "roles.manage", 3}},
    {drogon::Post, std::regex("/users/[A-Fa-f0-9-]{36}/ban"), {"user-service", false, "users.ban", 2}},
    {drogon::Delete, std::regex("/users/[A-Fa-f0-9-]{36}/ban"), {"user-service", false, "users.ban", 2}},
    {drogon::Get, std::regex("/audit"), {"user-service", false, "audit.read"}},
    {drogon::Get,
     std::regex("/nodes(?:/[^/]+(?:/children|/translations/[a-z]{2}(?:/history)?)?)?"),
     {"article-service", true}},
    {drogon::Get, std::regex("/(diff|search)"), {"article-service", true}},
    {drogon::Post, std::regex("/proposals"), {"article-service", false, "content.propose"}},
    {drogon::Get, std::regex("/proposals/[^/]+"), {"article-service"}},
    {drogon::Post, std::regex("/proposals/[^/]+/images"), {"article-service", false, "content.propose"}},
    {drogon::Post,
     std::regex("/moderation/proposals/(next|[^/]+/(approve|reject))"),
     {"article-service", false, "content.moderate", 2}},
    {drogon::Get, std::regex("/translations/[^/]+/comments"), {"comment-service", true}},
    {drogon::Get, std::regex("/comments/[^/]+/replies"), {"comment-service", true}},
    {drogon::Post, std::regex("/translations/[^/]+/comments"), {"comment-service", false, "comments.write"}},
    {drogon::Patch, std::regex("/comments/[^/]+"), {"comment-service", false, "comments.write"}},
    {drogon::Delete, std::regex("/comments/[^/]+"), {"comment-service", false, "comments.write"}},
    {drogon::Post, std::regex("/reports"), {"report-service", false, "reports.create"}},
    {drogon::Get, std::regex("/reports/me"), {"report-service"}},
    {drogon::Post,
     std::regex("/moderation/reports/(next|[^/]+/resolve)"),
     {"report-service", false, "reports.moderate", 2}},
    {drogon::Get, std::regex("/notifications(?:/stream)?"), {"notification-service"}},
    {drogon::Patch, std::regex("/notifications/[^/]+/read"), {"notification-service"}},
    {drogon::Delete, std::regex("/notifications/[^/]+"), {"notification-service"}}
};

bool allowedOrigin(const std::string &origin) {
    std::istringstream origins(env("CORS_ORIGINS"));
    std::string candidate;
    while (std::getline(origins, candidate, ','))
        if (candidate == origin)
            return true;
    return false;
}
}

Route resolve(const std::string &path, drogon::HttpMethod method) {
    bool known = false;
    for (const auto &rule : rules)
        if (std::regex_match(path, rule.pattern)) {
            known = true;
            if (rule.method == method)
                return rule.route;
        }
    throw ApiError(known ? 405 : 404, known ? "method_not_allowed" : "endpoint_not_found");
}

Identity authenticate(const Request &request) {
    auto authorization = request->getHeader("authorization");
    if (authorization.empty())
        return {};
    ensure(authorization.starts_with("Bearer "), 401, "invalid_token");
    auto actor = verifyAccessToken(authorization.substr(7));
    auto sessions = Sessions();
    ensure(!sessions.banned(actor.id), 403, "user_banned");
    ensure(sessions.current(actor), 401, "session_revoked");
    return actor;
}

void authorize(const Route &route, const Identity &actor) {
    if (route.publicAccess)
        return;
    ensure(!actor.id.empty(), 401, "authentication_required");
    ensure(
        roleRank(actor.role) >= route.minimumRole &&
            (route.permission.empty() || actor.permits(route.permission)),
        403, "permission_denied"
    );
}

void rateLimit(const std::string &key) {
    auto limit = envInt("RATE_LIMIT_REQUESTS", 120);
    auto window = envInt("RATE_LIMIT_WINDOW_SECONDS", 60);
    ensure(limit > 0 && window > 0, 503, "invalid_rate_limit_configuration");
    auto bucket = std::to_string(std::time(nullptr) / window);
    auto result = Redis().command(
        {"EVAL", R"(
local count=redis.call('INCR',KEYS[1])
if count==1 then redis.call('EXPIRE',KEYS[1],ARGV[1]) end
return count
)",
         "1", "rate:" + env("RATE_LIMIT_PREFIX", "lore") + ":" + key + ":" + bucket,
         std::to_string(window + 1)}
    );
    ensure(result.asInt64() <= limit, 429, "rate_limit_exceeded");
}

void decorate(const Request &request, const drogon::HttpResponsePtr &response) {
    auto origin = request->getHeader("origin");
    if (!origin.empty() && allowedOrigin(origin)) {
        response->addHeader("Access-Control-Allow-Origin", origin);
        response->addHeader("Vary", "Origin");
        response->addHeader("Access-Control-Expose-Headers", "Retry-After");
    }
    response->addHeader("X-Content-Type-Options", "nosniff");
    response->addHeader("Referrer-Policy", "strict-origin-when-cross-origin");
    if (response->statusCode() == drogon::k429TooManyRequests)
        response->addHeader("Retry-After", std::to_string(envInt("RATE_LIMIT_WINDOW_SECONDS", 60)));
}

void installProtections() {
    ensure(envInt("GATEWAY_MAX_BODY_BYTES", 2097152) > 0, 503, "invalid_request_size_limit");
    drogon::app().registerPreSendingAdvice(decorate);
    drogon::app().registerPreRoutingAdvice([](const Request &request, drogon::AdviceCallback &&reject,
                                              drogon::AdviceChainCallback &&next) {
        try {
            auto origin = request->getHeader("origin");
            ensure(origin.empty() || allowedOrigin(origin), 403, "origin_not_allowed");
            ensure(
                request->body().size() <= static_cast<size_t>(envInt("GATEWAY_MAX_BODY_BYTES", 2097152)), 413,
                "request_too_large"
            );
            Identity actor;
            try {
                actor = authenticate(request);
            } catch (...) {
                rateLimit("ip:" + sha256(request->peerAddr().toIp()));
                throw;
            }
            rateLimit(actor.id.empty() ? "ip:" + sha256(request->peerAddr().toIp()) : "user:" + actor.id);
            if (request->method() == drogon::Options) {
                auto method = request->getHeader("access-control-request-method");
                const std::map<std::string, drogon::HttpMethod> methods = {
                    {"GET", drogon::Get},
                    {"POST", drogon::Post},
                    {"PATCH", drogon::Patch},
                    {"PUT", drogon::Put},
                    {"DELETE", drogon::Delete}
                };
                auto verb = methods.find(method);
                ensure(verb != methods.end(), 400, "invalid_preflight_method");
                resolve(request->path(), verb->second);
                auto response = drogon::HttpResponse::newHttpResponse();
                response->setStatusCode(drogon::k204NoContent);
                response->addHeader("Access-Control-Allow-Methods", "GET,POST,PATCH,PUT,DELETE,OPTIONS");
                response->addHeader(
                    "Access-Control-Allow-Headers", "Authorization,Content-Type,Last-Event-ID"
                );
                response->addHeader("Access-Control-Max-Age", "600");
                reject(response);
                return;
            }
            request->attributes()->insert("gateway.identity", actor);
            next();
        } catch (const ApiError &error) {
            reject(jsonResponse(errorBody(error.what()), error.status));
        } catch (const std::exception &error) {
            log("error", "gateway_protection_failed", error.what());
            reject(jsonResponse(errorBody("gateway_dependency_unavailable"), 503));
        }
    });
}

std::string serviceEndpoint(const std::string &service) {
    std::string name = service;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
        return c == '-' ? '_' : std::toupper(c);
    });
    return env(name + "_URL", "http://" + service + ":8080");
}
}
