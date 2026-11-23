#pragma once
#include <drogon/orm/DbClient.h>
#include <functional>
namespace lore {
using Database = drogon::orm::DbClientPtr;
using Transaction = std::shared_ptr<drogon::orm::Transaction>;
Database connectDatabase(const std::string &connection);
void transact(const Database &db, const std::function<void(const Transaction &)> &write);
}
