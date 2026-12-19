#include "comment-service/service.hpp"
#include "shared/service_client.hpp"

namespace lore::comments {
Service::Service(Database db, EventBus &events) : store_(std::move(db), events) {}

void Service::install() {
    apiRoute("/internal/comments/[^/]+", {drogon::Get}, [this](const Request &request) {
        auto comment = store_.get(pathParts(request->path()).back());
        try {
            comment["article"] = serviceGet(
                "article-service", "/internal/translations/" + comment["translation_id"].asString()
            );
        } catch (const ApiError &error) {
            if (error.status != 404)
                throw;
        }
        return jsonResponse(comment);
    });
    apiRoute(
        "/(?:translations/[^/]+/comments|comments/[^/]+(?:/replies)?)",
        {drogon::Get, drogon::Post, drogon::Patch, drogon::Delete}, [this](const Request &request) {
            auto parts = pathParts(request->path());
            if (parts[0] == "translations" && parts.size() == 3) {
                requireIdentifier(parts[1]);
                auto target = serviceGet("article-service", "/internal/translations/" + parts[1]);
                if (request->method() == drogon::Get)
                    return jsonResponse(
                        store_.list(parts[1], "", request->getParameter("after"), queryLimit(request))
                    );
                if (request->method() == drogon::Post) {
                    auto body = requestBody(request);
                    ensure(body["text"].isString(), 400, "comment_text_required");
                    ensure(
                        !body.isMember("parent_id") || body["parent_id"].isNull() ||
                            body["parent_id"].isString(),
                        400, "invalid_parent_id"
                    );
                    auto parent = body["parent_id"].isString() ? body["parent_id"].asString() : "";
                    return jsonResponse(
                        store_.create(identity(request), parts[1], parent, body["text"].asString(), target),
                        201
                    );
                }
            }
            if (parts[0] == "comments" && parts.size() == 3 && parts[2] == "replies" &&
                request->method() == drogon::Get) {
                auto parent = store_.get(parts[1]);
                serviceGet(
                    "article-service", "/internal/translations/" + parent["translation_id"].asString()
                );
                return jsonResponse(store_.list(
                    parent["translation_id"].asString(), parts[1], request->getParameter("after"),
                    queryLimit(request)
                ));
            }
            if (parts[0] == "comments" && parts.size() == 2) {
                auto actor = identity(request);
                if (request->method() == drogon::Patch) {
                    auto body = requestBody(request);
                    ensure(body["text"].isString(), 400, "comment_text_required");
                    return jsonResponse(store_.edit(actor, parts[1], body["text"].asString()));
                }
                if (request->method() == drogon::Delete) {
                    store_.erase(actor, parts[1]);
                    return jsonResponse(Json::Value(), 204);
                }
            }
            throw ApiError(404, "endpoint_not_found");
        }
    );
}
}
