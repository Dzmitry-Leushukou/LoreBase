#include "shared/database.hpp"
#include "shared/config.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <future>
#include <sstream>
#include <vector>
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
    if (!result.get()) throw std::runtime_error("transaction_commit_failed");
}
void migrate(const Database &db, const std::string &directory) {
    std::vector<std::filesystem::path> paths;
    for (const auto &entry : std::filesystem::directory_iterator(directory))
        if (entry.path().extension() == ".sql") paths.push_back(entry.path());
    std::sort(paths.begin(), paths.end());
    transact(db, [&](const Transaction &tx) {
        tx->execSqlSync("SELECT pg_advisory_xact_lock(418024)");
        tx->execSqlSync("CREATE TABLE IF NOT EXISTS schema_migrations (name TEXT PRIMARY KEY, applied_at TIMESTAMPTZ NOT NULL DEFAULT now())");
        tx->execSqlSync("CREATE TABLE IF NOT EXISTS event_receipts (event_id UUID PRIMARY KEY, received_at TIMESTAMPTZ NOT NULL DEFAULT now())");
        for (const auto &path : paths) {
            auto name = path.filename().string();
            if (!tx->execSqlSync("SELECT name FROM schema_migrations WHERE name=$1", name).empty()) continue;
            std::ifstream file(path);
            std::ostringstream sql;
            sql << file.rdbuf();
            tx->execSqlSync(sql.str());
            tx->execSqlSync("INSERT INTO schema_migrations(name) VALUES($1)", name);
            log("info", "migration_applied", name);
        }
    });
}
}
