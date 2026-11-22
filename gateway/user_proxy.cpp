#include "gateway/user_proxy.hpp"
#include "shared/api.hpp"
#include "shared/security.hpp"
#include "shared/redis.hpp"
#include <regex>
namespace lore {
void installUserProxy() {
    apiRoute("/(?:auth/.*|users/.*|audit)", {drogon::Get,drogon::Post,drogon::Patch,drogon::Put,drogon::Delete}, [](const Request &request) {
        auto path = request->path();
        bool publicPath = (request->method()==drogon::Post && (path=="/auth/register" || path=="/auth/login" || path=="/auth/refresh")) || (request->method()==drogon::Get && std::regex_match(path,std::regex("/users/[A-Fa-f0-9-]{36}")));
        auto authorization = request->getHeader("authorization");
        Identity actor;
        if (!authorization.empty()) {
            ensure(authorization.starts_with("Bearer "),401,"invalid_token");
            actor=verifyAccessToken(authorization.substr(7));
            ensure(Sessions().current(actor),401,"session_revoked");
        } else ensure(publicPath,401,"authentication_required");
        auto upstream = drogon::HttpRequest::newHttpRequest();
        upstream->setMethod(request->method());
        upstream->setPath(path);
        upstream->setBody(std::string(request->body()));
        for (const auto &[key,value] : request->parameters()) upstream->setParameter(key,value);
        auto contentType = request->getHeader("content-type");
        if (!contentType.empty()) upstream->addHeader("content-type",contentType);
        if (!actor.id.empty()) {
            upstream->addHeader("x-user-id",actor.id);
            upstream->addHeader("x-user-role",actor.role);
            upstream->addHeader("x-user-permissions",compactJson(actor.permissions));
        }
        thread_local auto client = drogon::HttpClient::newHttpClient("http://user-service:8080");
        auto [status,response] = client->sendRequest(upstream,15);
        ensure(status==drogon::ReqResult::Ok && response,503,"user_service_unavailable");
        return response;
    });
}
}
