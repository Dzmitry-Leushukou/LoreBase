#include "article-service/service.hpp"
#include "article-service/content.hpp"
#include <regex>

namespace lore::articles {
namespace {
int integer(const Request &request, const std::string &name, int fallback, int maximum) {
    auto value = request->getParameter(name);
    if (value.empty())
        return fallback;
    ensure(std::regex_match(value, std::regex("[0-9]{1,7}")), 400, "invalid_" + name);
    auto number = std::stoi(value);
    ensure(number >= 0 && number <= maximum && (name != "limit" || number > 0), 400, "invalid_" + name);
    return number;
}
}

Service::Service(Store store, Database db, EventBus &events)
    : store_(std::move(store)), proposals_(std::move(db), events) {
    events.subscribe(
        "article.node-deletions", "report.node_deletion.accepted",
        [this, &events](const Transaction &tx, const Event &event) {
            store_.deleteRequested(tx, event, events);
        }
    );
}

void Service::install() {
    apiRoute("/internal/(?:nodes|translations)/[^/]+", {drogon::Get}, [this](const Request &request) {
        auto parts = pathParts(request->path());
        return jsonResponse(
            parts[1] == "nodes" ? store_.internalNode(parts[2]) : store_.internalTranslation(parts[2])
        );
    });
    apiRoute("/(?:nodes(?:/.*)?|search|diff)", {drogon::Get}, [this](const Request &request) {
        return read(request);
    });
    apiRoute(
        "/(?:proposals(?:/.*)?|moderation/proposals/.*)", {drogon::Get, drogon::Post},
        [this](const Request &request) {
            auto actor = identity(request);
            auto parts = pathParts(request->path());
            if (parts.size() == 1 && request->method() == drogon::Post)
                return jsonResponse(proposals_.create(actor, requestBody(request)), 201);
            if (parts.size() == 2 && request->method() == drogon::Get)
                return jsonResponse(proposals_.get(actor, parts[1]));
            if (parts.size() == 3 && parts[0] == "proposals" && parts[2] == "images" &&
                request->method() == drogon::Post)
                return jsonResponse(proposals_.upload(actor, parts[1], requestBody(request)));
            if (parts.size() == 3 && parts[0] == "moderation" && parts[2] == "next" &&
                request->method() == drogon::Post) {
                auto proposal = proposals_.next(actor);
                return jsonResponse(proposal, proposal.isNull() ? 204 : 200);
            }
            if (parts.size() == 4 && parts[0] == "moderation" &&
                (parts[3] == "approve" || parts[3] == "reject") && request->method() == drogon::Post)
                return jsonResponse(proposals_.decide(
                    actor, parts[2], parts[3] == "approve",
                    request->body().empty() ? Json::Value(Json::objectValue) : requestBody(request)
                ));
            throw ApiError(404, "endpoint_not_found");
        }
    );
    apiRoute("/internal/edits", {drogon::Get}, [this](const Request &request) {
        return jsonResponse(proposals_.own(
            identity(request), request->getParameter("before"), integer(request, "limit", 30, 100)
        ));
    });
    maintenance_ = std::jthread([this](std::stop_token stop) {
        while (!stop.stop_requested()) {
            try {
                proposals_.cleanup();
            } catch (const std::exception &error) {
                log("error", "image_cleanup_failed", error.what());
            }
            std::unique_lock lock(maintenanceMutex_);
            maintenanceWake_.wait_for(lock, stop, std::chrono::seconds(900), [] { return false; });
        }
    });
}

drogon::HttpResponsePtr Service::read(const Request &request) {
    auto requested = request->getParameter("lang");
    auto language = requested.empty() ? std::string("en") : requested;
    ensure(language == "en" || language == "ru", 400, "unsupported_language");
    auto parts = pathParts(request->path());
    Json::Value result;
    if (parts[0] == "search") {
        auto query = request->getParameter("q");
        ensure(query.size() <= 500, 400, "search_query_too_long");
        result = store_.search(
            query, requested, request->getParameter("branch"), integer(request, "offset", 0, 1000000),
            integer(request, "limit", 20, 100)
        );
    } else if (parts[0] == "diff")
        result = store_.diff(request->getParameter("from"), request->getParameter("to"));
    else if (parts.size() == 1 && request->getParameter("tree") == "1")
        result = store_.tree(language);
    else if (parts.size() == 1)
        result = store_.children("", language);
    else if (parts.size() == 2)
        result = store_.node(parts[1], language);
    else if (parts.size() == 3 && parts[2] == "children")
        result = store_.children(parts[1], language);
    else if (parts.size() >= 4 && parts[2] == "translations") {
        ensure(parts[3] == "en" || parts[3] == "ru", 400, "unsupported_language");
        if (parts.size() == 4)
            result = store_.translation(parts[1], parts[3]);
        else if (parts.size() == 5 && parts[4] == "history")
            result = store_.history(
                parts[1], parts[3], request->getParameter("before"), integer(request, "limit", 30, 100)
            );
        else
            throw ApiError(404, "endpoint_not_found");
    } else
        throw ApiError(404, "endpoint_not_found");
    return jsonResponse(result, result.isMember("error") ? 404 : 200);
}
}
