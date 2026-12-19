#include "shared/database.hpp"
#include <future>

namespace lore {
Database connectDatabase(const std::string &connection) {
    auto db = drogon::orm::DbClient::newPgClient(connection, 4);
    db->execSqlSync("SELECT 1");
    return db;
}

void transact(const Database &db, const std::function<void(const Transaction &)> &write) {
    auto committed = std::make_shared<std::promise<bool>>();
    auto result = committed->get_future();
    auto tx = db->newTransaction([committed](bool success) { committed->set_value(success); });
    try {
        write(tx);
    } catch (...) {
        tx->rollback();
        tx.reset();
        throw;
    }
    tx.reset();
    if (!result.get())
        throw std::runtime_error("transaction_commit_failed");
}
}
