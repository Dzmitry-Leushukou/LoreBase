#pragma once
#include "article-service/store.hpp"
namespace lore::articles {
class Service {
  public:
    explicit Service(Store store);
    void install();
  private:
    drogon::HttpResponsePtr read(const Request &request);
    Store store_;
};
}
