#pragma once
#include "gateway/stream.hpp"
namespace lore::gateway {
class Service {
  public:
    void install();
    void stop();
  private:
    StreamProxy streams_;
};
}
