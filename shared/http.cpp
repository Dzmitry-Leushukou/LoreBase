#include "shared/http.hpp"

namespace lore {
drogon::HttpResponsePtr jsonResponse(const Json::Value &body, int status) {
    auto response = status == 204 || status == 304 ? drogon::HttpResponse::newHttpResponse()
                                                   : drogon::HttpResponse::newHttpJsonResponse(body);
    response->setStatusCode(static_cast<drogon::HttpStatusCode>(status));
    return response;
}

void startService(const Config &config, const Database &db) {
    drogon::app().setLogLevel(trantor::Logger::kWarn);
    drogon::app().registerHandler(
        "/health",
        [db, config](const Request &, Reply &&reply) {
            Json::Value result;
            try {
                db->execSqlSync("SELECT 1");
                result["status"] = "ok";
                result["service"] = config.service;
                reply(jsonResponse(result));
            } catch (...) {
                result["status"] = "unavailable";
                reply(jsonResponse(result, 503));
            }
        },
        {drogon::Get}
    );
    auto limit = static_cast<size_t>(
        envInt(config.service == "gateway" ? "GATEWAY_MAX_BODY_BYTES" : "SERVICE_MAX_BODY_BYTES", 2097152)
    );
    drogon::app()
        .setUploadPath("/tmp/lore-uploads")
        .setThreadNum(4)
        .setClientMaxBodySize(limit)
        .setClientMaxMemoryBodySize(limit)
        .addListener("0.0.0.0", config.port);
    log("info", "service_started");
    drogon::app().run();
}

void installGatewayRoutes() {
    drogon::app().registerHandlerViaRegex(
        "/services/([a-z-]+)/health",
        [](const Request &, Reply &&reply, std::string service) {
            if (service != "user-service" && service != "article-service" && service != "comment-service" &&
                service != "report-service" && service != "notification-service") {
                Json::Value error;
                error["error"] = "unknown_service";
                reply(jsonResponse(error, 404));
                return;
            }
            auto client = drogon::HttpClient::newHttpClient("http://" + service + ":8080");
            auto request = drogon::HttpRequest::newHttpRequest();
            request->setPath("/health");
            client->sendRequest(
                request, [client, reply = std::move(reply)](
                             drogon::ReqResult result, const drogon::HttpResponsePtr &response
                         ) {
                    if (result == drogon::ReqResult::Ok)
                        reply(response);
                    else {
                        Json::Value error;
                        error["error"] = "service_unavailable";
                        reply(jsonResponse(error, 503));
                    }
                }
            );
        },
        {drogon::Get}
    );
}
}
