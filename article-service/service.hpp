#pragma once
#include "article-service/store.hpp"
#include "article-service/proposals.hpp"
#include <condition_variable>
#include <thread>

namespace lore::articles {
class Service {
public:
    Service(Store store, Database db, EventBus &events);
    void install();

private:
    drogon::HttpResponsePtr read(const Request &request);
    Store store_;
    Proposals proposals_;
    std::mutex maintenanceMutex_;
    std::condition_variable_any maintenanceWake_;
    std::jthread maintenance_;
};
}
