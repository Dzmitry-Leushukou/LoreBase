#include "gateway/stream.hpp"
#include "gateway/policy.hpp"
#include <curl/curl.h>
#include <condition_variable>
#include <ctime>
#include <regex>

namespace lore::gateway {
struct StreamProxy::Connection : std::enable_shared_from_this<Connection> {
    Identity actor;
    Reply reply;
    std::string lastEventId;
    std::thread worker;
    std::atomic<bool> stopped{false};
    std::atomic<bool> finished{false};
    std::mutex mutex;
    std::condition_variable ready;
    drogon::ResponseStreamPtr stream;
    bool replied = false;
    long upstreamStatus = 0;
    bool eventStream = false;
    std::chrono::steady_clock::time_point checked{};
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

    bool valid() {
        if (stopped || actor.expires <= std::time(nullptr))
            return false;
        auto now = std::chrono::steady_clock::now();
        if (!replied && now - started > std::chrono::seconds(5))
            return false;
        if (now - checked < std::chrono::milliseconds(200))
            return true;
        checked = now;
        try {
            auto sessions = Sessions();
            return !sessions.banned(actor.id) && sessions.current(actor);
        } catch (...) {
            return false;
        }
    }

    void close() {
        stopped = true;
        std::lock_guard lock(mutex);
        if (stream) {
            stream->close();
            stream.reset();
        }
        ready.notify_all();
    }

    void fail(int status, const std::string &message) {
        if (replied)
            return;
        replied = true;
        auto callback = std::move(reply);
        callback(jsonResponse(errorBody(message), status));
    }

    static size_t header(char *bytes, size_t size, size_t count, void *context) {
        auto &self = *static_cast<Connection *>(context);
        auto length = size * count;
        std::string line(bytes, length);
        if (line.starts_with("HTTP/")) {
            auto space = line.find(' ');
            if (space != std::string::npos)
                self.upstreamStatus = std::strtol(line.c_str() + space + 1, nullptr, 10);
        }
        std::transform(line.begin(), line.end(), line.begin(), [](unsigned char c) {
            return std::tolower(c);
        });
        if (line.starts_with("content-type:") && line.find("text/event-stream") != std::string::npos)
            self.eventStream = true;
        if (line == "\r\n" && self.upstreamStatus >= 200 && !self.replied) {
            if (self.upstreamStatus != 200 || !self.eventStream || !self.valid())
                return 0;
            self.replied = true;
            auto connection = self.shared_from_this();
            auto response = drogon::HttpResponse::newAsyncStreamResponse(
                [connection](drogon::ResponseStreamPtr stream) {
                    std::lock_guard lock(connection->mutex);
                    if (connection->stopped) {
                        stream->close();
                        return;
                    }
                    connection->stream = std::move(stream);
                    connection->ready.notify_all();
                },
                true
            );
            response->setContentTypeString("text/event-stream");
            response->addHeader("Cache-Control", "no-cache, no-transform");
            response->addHeader("X-Accel-Buffering", "no");
            auto callback = std::move(self.reply);
            callback(response);
        }
        return length;
    }

    static size_t write(char *bytes, size_t size, size_t count, void *context) {
        auto &self = *static_cast<Connection *>(context);
        if (!self.valid())
            return 0;
        std::unique_lock lock(self.mutex);
        if (!self.ready.wait_for(lock, std::chrono::seconds(5), [&] { return self.stream || self.stopped; }))
            return 0;
        auto length = size * count;
        return !self.stopped && self.stream && self.stream->send(std::string(bytes, length)) ? length : 0;
    }

    static int progress(void *context, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
        return static_cast<Connection *>(context)->valid() ? 0 : 1;
    }

    void run() {
        auto curl = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>(curl_easy_init(), curl_easy_cleanup);
        if (!curl) {
            fail(503, "stream_unavailable");
            finished = true;
            return;
        }
        auto endpoint = serviceEndpoint("notification-service") + "/notifications/stream";
        auto headers = curl_slist_append(nullptr, "Accept: text/event-stream");
        headers = curl_slist_append(headers, ("X-User-Id: " + actor.id).c_str());
        headers = curl_slist_append(headers, ("X-User-Role: " + actor.role).c_str());
        headers =
            curl_slist_append(headers, ("X-User-Permissions: " + compactJson(actor.permissions)).c_str());
        if (!lastEventId.empty())
            headers = curl_slist_append(headers, ("Last-Event-ID: " + lastEventId).c_str());
        curl_easy_setopt(curl.get(), CURLOPT_URL, endpoint.c_str());
        curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT, 5L);
        curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl.get(), CURLOPT_NOPROXY, "*");
        curl_easy_setopt(curl.get(), CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
        curl_easy_setopt(curl.get(), CURLOPT_HEADERFUNCTION, header);
        curl_easy_setopt(curl.get(), CURLOPT_HEADERDATA, this);
        curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, write);
        curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, this);
        curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl.get(), CURLOPT_XFERINFOFUNCTION, progress);
        curl_easy_setopt(curl.get(), CURLOPT_XFERINFODATA, this);
        curl_easy_perform(curl.get());
        curl_slist_free_all(headers);
        if (!replied)
            fail(503, "notification_stream_unavailable");
        close();
        finished = true;
    }
};

StreamProxy::StreamProxy() {
    ensure(curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK, 503, "stream_runtime_unavailable");
}

StreamProxy::~StreamProxy() {
    stop();
}

void StreamProxy::open(const Request &request, const Identity &actor, Reply reply) {
    auto connection = std::make_shared<Connection>();
    connection->actor = actor;
    connection->reply = std::move(reply);
    connection->lastEventId = request->getHeader("last-event-id");
    ensure(
        connection->lastEventId.size() <= 128 &&
            connection->lastEventId.find_first_of("\r\n") == std::string::npos,
        400, "invalid_last_event_id"
    );
    std::lock_guard lock(mutex_);
    for (auto iterator = connections_.begin(); iterator != connections_.end();) {
        if ((*iterator)->finished) {
            if ((*iterator)->worker.joinable())
                (*iterator)->worker.join();
            iterator = connections_.erase(iterator);
        } else
            ++iterator;
    }
    connections_.push_back(connection);
    connection->worker = std::thread([connection] { connection->run(); });
}

void StreamProxy::stop() {
    std::lock_guard lock(mutex_);
    for (auto &connection : connections_)
        connection->close();
    for (auto &connection : connections_)
        if (connection->worker.joinable())
            connection->worker.join();
    connections_.clear();
}
}
