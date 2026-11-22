#pragma once
#include "comment-service/store.hpp"
namespace lore::comments {
class Service {
  public:
    Service(Database db,EventBus &events);
    void install();
  private:
    Store store_;
};
}
