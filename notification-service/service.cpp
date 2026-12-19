#include "notification-service/service.hpp"
#include "shared/service_client.hpp"

namespace lore::notifications {
bool Service::Connection::send(const Json::Value &value) {
    auto nextTime = value["created_at"].asString(), nextId = value["id"].asString();
    if (!time.empty() && std::tie(nextTime, nextId) <= std::tie(time, id))
        return true;
    if (!stream->send("id: " + nextId + "\nevent: notification\ndata: " + compactJson(value) + "\n\n"))
        return false;
    time = nextTime;
    id = nextId;
    return true;
}

Service::Service(Database db, EventBus &events) : store_(std::move(db)) {
    events.subscribe(
        "notification.events", "#",
        [this](const Transaction &tx, const Event &event) { store_.receive(tx, event); },
        [this](const Event &event) { deliver(event); }
    );
    heartbeat_ = std::jthread([this](std::stop_token stop) {
        std::unique_lock lock(mutex_);
        while (!stop.stop_requested()) {
            wake_.wait_for(lock, stop, std::chrono::seconds(10), [] { return false; });
            for (auto iterator = connections_.begin(); iterator != connections_.end();) {
                std::erase_if(iterator->second, [](Connection &connection) {
                    return !connection.stream->send(": keepalive\n\n");
                });
                if (iterator->second.empty())
                    iterator = connections_.erase(iterator);
                else
                    ++iterator;
            }
        }
    });
}

Service::~Service() {
    heartbeat_.request_stop();
    wake_.notify_all();
    heartbeat_.join();
    std::lock_guard lock(mutex_);
    for (auto &[user, connections] : connections_)
        for (auto &connection : connections)
            connection.stream->close();
}

void Service::deliver(const Event &event) {
    std::lock_guard lock(mutex_);
    auto value = store_.byEvent(event.id);
    if (value.isNull())
        return;
    auto found = connections_.find(value["recipient_id"].asString());
    if (found != connections_.end())
        std::erase_if(found->second, [&](Connection &connection) { return !connection.send(value); });
}

void Service::install() {
    apiRoute(
        "/notifications(?:/[^/]+(?:/read)?)?", {drogon::Get, drogon::Patch, drogon::Delete},
        [this](const Request &request) {
            auto actor = identity(request);
            auto parts = pathParts(request->path());
            if (parts.size() == 1 && request->method() == drogon::Get)
                return jsonResponse(
                    store_.list(actor.id, request->getParameter("before"), queryLimit(request))
                );
            if (parts.size() == 2 && parts[1] == "stream" && request->method() == drogon::Get) {
                auto after = request->getHeader("last-event-id");
                store_.validateCursor(actor.id, after);
                auto response = drogon::HttpResponse::newAsyncStreamResponse(
                    [this, user = actor.id, after](drogon::ResponseStreamPtr stream) {
                        std::lock_guard lock(mutex_);
                        Connection connection{std::move(stream), "", ""};
                        if (!connection.stream->send(": connected\n\n"))
                            return;
                        try {
                            for (const auto &value : store_.replay(user, after))
                                if (!connection.send(value))
                                    return;
                            connections_[user].push_back(std::move(connection));
                        } catch (const std::exception &error) {
                            connection.stream->close();
                            log("error", "notification_replay_failed", error.what());
                        }
                    },
                    true
                );
                response->setContentTypeString("text/event-stream");
                response->addHeader("Cache-Control", "no-cache, no-transform");
                response->addHeader("X-Accel-Buffering", "no");
                return response;
            }
            if ((parts.size() == 2 && request->method() == drogon::Delete) ||
                (parts.size() == 3 && parts[2] == "read" && request->method() == drogon::Patch)) {
                store_.change(actor.id, parts[1], request->method() == drogon::Delete);
                return jsonResponse(Json::Value(), 204);
            }
            throw ApiError(404, "endpoint_not_found");
        }
    );
}
}
