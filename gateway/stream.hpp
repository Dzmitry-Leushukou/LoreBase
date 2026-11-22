#pragma once
#include "shared/api.hpp"
#include <atomic>
#include <mutex>
#include <thread>
namespace lore::gateway {
class StreamProxy {
  public:
    StreamProxy();
    ~StreamProxy();
    void open(const Request &request, const Identity &actor, Reply reply);
    void stop();
  private:
    struct Connection;
    std::mutex mutex_;
    std::vector<std::shared_ptr<Connection>> connections_;
};
}
