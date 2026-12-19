#include "gateway/service.hpp"
#include "gateway/policy.hpp"

namespace lore::gateway {
void Service::install() {
    installProtections();
    drogon::app().registerHandlerViaRegex(
        "/.*",
        [this](const Request &request, Reply &&reply) {
            try {
                auto route = resolve(request->path(), request->method());
                auto actor = request->attributes()->get<Identity>("gateway.identity");
                authorize(route, actor);
                if (request->path() == "/notifications/stream") {
                    streams_.open(request, actor, reply);
                    return;
                }
                auto upstream = drogon::HttpRequest::newHttpRequest();
                upstream->setMethod(request->method());
                upstream->setPath(request->path());
                upstream->setBody(std::string(request->body()));
                for (const auto &[key, value] : request->parameters())
                    upstream->setParameter(key, value);
                auto contentType = request->getHeader("content-type");
                if (!contentType.empty())
                    upstream->addHeader("Content-Type", contentType);
                if (!actor.id.empty()) {
                    upstream->addHeader("X-User-Id", actor.id);
                    upstream->addHeader("X-User-Role", actor.role);
                    upstream->addHeader("X-User-Permissions", compactJson(actor.permissions));
                }
                thread_local std::map<std::string, drogon::HttpClientPtr> clients;
                auto &client = clients[route.service];
                if (!client)
                    client = drogon::HttpClient::newHttpClient(serviceEndpoint(route.service));
                client->sendRequest(
                    upstream,
                    [client, reply = std::move(reply),
                     service =
                         route.service](drogon::ReqResult status, const drogon::HttpResponsePtr &response) {
                        if (status != drogon::ReqResult::Ok || !response) {
                            reply(jsonResponse(errorBody(service + "_unavailable"), 503));
                            return;
                        }
                        if (response->statusCode() == drogon::k404NotFound &&
                            response->getHeader("content-type").find("application/json") ==
                                std::string::npos) {
                            reply(jsonResponse(errorBody(service + "_not_implemented"), 503));
                            return;
                        }
                        auto forwarded = drogon::HttpResponse::newHttpResponse();
                        forwarded->setStatusCode(response->statusCode());
                        forwarded->setContentTypeString(response->contentTypeString());
                        forwarded->setBody(std::string(response->body()));
                        for (const auto &[name, value] : response->headers()) {
                            if (name != "connection" && name != "keep-alive" && name != "transfer-encoding" &&
                                name != "content-length" && name != "content-type" && name != "server" &&
                                name != "date")
                                forwarded->addHeader(name, value);
                        }
                        reply(forwarded);
                    },
                    15
                );
            } catch (const ApiError &error) {
                reply(jsonResponse(errorBody(error.what()), error.status));
            } catch (const std::exception &error) {
                log("error", "gateway_request_failed", error.what());
                reply(jsonResponse(errorBody("gateway_dependency_unavailable"), 503));
            }
        },
        {drogon::Get, drogon::Post, drogon::Patch, drogon::Put, drogon::Delete, drogon::Head}
    );
}

void Service::stop() {
    streams_.stop();
}
}
