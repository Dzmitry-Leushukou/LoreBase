#include "shared/api.hpp"
#include <trantor/net/EventLoopThread.h>
#include <iostream>
#include <sstream>
int main() {
    try {
        std::ostringstream input; input<<std::cin.rdbuf();
        auto body=lore::parseJson(input.str());
        auto request=drogon::HttpRequest::newHttpJsonRequest(body);
        request->setMethod(drogon::Post); request->setPath("/internal/seed");
        request->addHeader("X-Seed-Secret",lore::env("ARTICLE_SEED_SECRET"));
        trantor::EventLoopThread thread;
        thread.run();
        auto client=drogon::HttpClient::newHttpClient("http://127.0.0.1:8080",thread.getLoop());
        auto [status,response]=client->sendRequest(request,15);
        if (status!=drogon::ReqResult::Ok || !response || response->statusCode()!=drogon::k200OK) {
            std::cerr<<(response ? std::string(response->body()) : "seed_request_failed")<<'\n'; return 1;
        }
        std::cout<<response->body()<<'\n';
        return 0;
    } catch (const std::exception &error) { std::cerr<<error.what()<<'\n'; return 1; }
}
