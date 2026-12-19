#include "gateway/service.hpp"
#include "shared/http.hpp"
#include <trantor/net/TcpServer.h>
#include <trantor/utils/MsgBuffer.h>
#include <algorithm>
#include <map>
#include <sstream>
using namespace lore;

std::string chunk(const std::string &body) {
    std::ostringstream result;
    result << std::hex << body.size() << "\r\n" << body << "\r\n";
    return result.str();
}

void echo(const trantor::TcpConnectionPtr &connection, const std::string &input, const std::string &service) {
    std::istringstream lines(input);
    std::string line, method, path;
    std::getline(lines, line);
    std::istringstream first(line);
    first >> method >> path;
    std::map<std::string, std::string> headers;
    while (std::getline(lines, line)) {
        auto colon = line.find(':');
        if (colon == std::string::npos)
            continue;
        auto name = line.substr(0, colon);
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
            return std::tolower(c);
        });
        auto value = line.substr(colon + 1);
        if (!value.empty() && value.back() == '\r')
            value.pop_back();
        while (!value.empty() && value.front() == ' ')
            value.erase(value.begin());
        headers[name] = value;
    }
    Json::Value data;
    data["service"] = service;
    data["method"] = method;
    data["path"] = path;
    data["actor"] = headers["x-user-id"];
    data["role"] = headers["x-user-role"];
    auto status = path.find("q=unavailable") == std::string::npos ? "200 OK" : "503 Service Unavailable";
    auto body = compactJson(data);
    connection->send(
        "HTTP/1.1 " + std::string(status) + "\r\nContent-Type: application/json\r\nContent-Length: " +
        std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body
    );
    connection->shutdown();
}

int main() {
    try {
        auto loop = drogon::app().getLoop();
        trantor::TcpServer source(loop, trantor::InetAddress("127.0.0.1", 18081), "sse-fixture");
        std::map<trantor::TcpConnectionPtr, std::string> buffers;
        std::vector<std::weak_ptr<trantor::TcpConnection>> streams;
        source.setConnectionCallback([&](const trantor::TcpConnectionPtr &connection) {
            if (!connection->connected())
                buffers.erase(connection);
        });
        source.setRecvMessageCallback([&](const trantor::TcpConnectionPtr &connection,
                                          trantor::MsgBuffer *buffer) {
            auto &input = buffers[connection];
            input.append(buffer->peek(), buffer->readableBytes());
            buffer->retrieveAll();
            if (input.find("\r\n\r\n") == std::string::npos)
                return;
            if (!input.starts_with("GET /notifications/stream ")) {
                echo(connection, input, "notification-service");
                buffers.erase(connection);
                return;
            }
            std::istringstream lines(input);
            std::string line;
            std::map<std::string, std::string> headers;
            while (std::getline(lines, line)) {
                auto colon = line.find(':');
                if (colon == std::string::npos)
                    continue;
                auto name = line.substr(0, colon);
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
                    return std::tolower(c);
                });
                auto value = line.substr(colon + 1);
                if (!value.empty() && value.back() == '\r')
                    value.pop_back();
                while (!value.empty() && value.front() == ' ')
                    value.erase(value.begin());
                headers[name] = value;
            }
            Json::Value data;
            data["actor"] = headers["x-user-id"];
            data["last"] = headers["last-event-id"];
            connection->send(
                "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nTransfer-Encoding: chunked\r\nCache-Control: no-cache\r\n\r\n" +
                chunk("id: 42\nevent: probe\nda") + chunk("ta: " + compactJson(data) + "\n\n")
            );
            if (headers["last-event-id"] == "close") {
                connection->send("0\r\n\r\n");
                connection->shutdown();
            } else
                streams.push_back(connection);
            buffers.erase(connection);
        });
        source.start();
        std::vector<std::unique_ptr<trantor::TcpServer>> targets;
        int port = 18082;
        for (const auto &service : {"user-service", "article-service", "comment-service", "report-service"}) {
            auto target = std::make_unique<trantor::TcpServer>(
                loop, trantor::InetAddress("127.0.0.1", port++), service
            );
            target->setConnectionCallback([&](const trantor::TcpConnectionPtr &connection) {
                if (!connection->connected())
                    buffers.erase(connection);
            });
            target->setRecvMessageCallback(
                [&, service](const trantor::TcpConnectionPtr &connection, trantor::MsgBuffer *buffer) {
                    auto &input = buffers[connection];
                    input.append(buffer->peek(), buffer->readableBytes());
                    buffer->retrieveAll();
                    if (input.find("\r\n\r\n") == std::string::npos)
                        return;
                    echo(connection, input, service);
                    buffers.erase(connection);
                }
            );
            target->start();
            targets.push_back(std::move(target));
        }
        loop->runEvery(0.1, [&] {
            for (auto iterator = streams.begin(); iterator != streams.end();) {
                auto connection = iterator->lock();
                if (!connection || !connection->connected())
                    iterator = streams.erase(iterator);
                else {
                    connection->send(chunk(": keepalive\n\n"));
                    ++iterator;
                }
            }
        });
        gateway::Service gateway;
        gateway.install();
        Config config;
        auto db = connectDatabase(config.database);
        startService(config, db);
        gateway.stop();
        return 0;
    } catch (const std::exception &error) {
        log("fatal", "gateway_fixture_failed", error.what());
        return 1;
    }
}
