#include "report-service/service.hpp"
#include "shared/service_client.hpp"

namespace lore::reports {
namespace {
void describe(Json::Value &report) {
    try {
        bool comment = report["type"] == "comment";
        report["target_details"] = serviceGet(
            comment ? "comment-service" : "article-service",
            (comment ? "/internal/comments/" : "/internal/nodes/") + report["target_id"].asString()
        );
    } catch (const ApiError &error) {
        if (error.status != 404)
            throw;
        report["target_details"] = Json::Value();
    }
}
}

Service::Service(Database db, EventBus &events) : store_(std::move(db), events) {}

void Service::install() {
    apiRoute(
        "/(?:reports(?:/me)?|moderation/reports/.*)", {drogon::Get, drogon::Post},
        [this](const Request &request) {
            auto actor = identity(request);
            auto parts = pathParts(request->path());
            if (request->path() == "/reports" && request->method() == drogon::Post)
                return jsonResponse(store_.create(actor, requestBody(request)), 201);
            if (request->path() == "/reports/me" && request->method() == drogon::Get) {
                auto result = store_.own(actor, request->getParameter("before"), queryLimit(request));
                for (auto &report : result["items"])
                    describe(report);
                return jsonResponse(result);
            }
            if (request->path() == "/moderation/reports/next" && request->method() == drogon::Post) {
                auto report = store_.next(actor);
                if (!report.isNull())
                    describe(report);
                return jsonResponse(report, report.isNull() ? 204 : 200);
            }
            if (parts.size() == 4 && parts[0] == "moderation" && parts[3] == "resolve" &&
                request->method() == drogon::Post)
                return jsonResponse(store_.resolve(actor, parts[2], requestBody(request)));
            throw ApiError(404, "endpoint_not_found");
        }
    );
}
}
