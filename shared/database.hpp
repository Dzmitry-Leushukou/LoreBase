#pragma once
#include <drogon/orm/DbClient.h>
#include <functional>
#include <utility>

namespace lore {
using Database = drogon::orm::DbClientPtr;
using Transaction = std::shared_ptr<drogon::orm::Transaction>;
Database connectDatabase(const std::string &connection);
void transact(const Database &db, const std::function<void(const Transaction &)> &write);

template <typename Client, typename... Arguments>
bool exists(const Client &client, const std::string &sql, Arguments &&...arguments) {
    return !client->execSqlSync(sql, std::forward<Arguments>(arguments)...).empty();
}
}
