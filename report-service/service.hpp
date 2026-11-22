#pragma once
#include "report-service/store.hpp"
namespace lore::reports {
class Service {
  public:
    Service(Database db,EventBus &events);
    void install();
  private:
    Store store_;
};
}
