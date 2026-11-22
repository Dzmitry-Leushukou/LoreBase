#include "shared/database.hpp"
#include "shared/config.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <future>
#include <sstream>
#include <vector>
namespace lore {
namespace {
std::vector<std::string> statements(const std::string &sql) {
    std::vector<std::string> output;
    std::string current, dollar;
    char quote = 0;
    for (size_t index=0; index<sql.size(); ++index) {
        auto ch=sql[index];
        if (!dollar.empty()) {
            if (sql.compare(index,dollar.size(),dollar)==0) {
                current+=dollar; index+=dollar.size()-1; dollar.clear();
            } else current+=ch;
        } else if (quote) {
            current+=ch;
            if (ch==quote) {
                if (index+1<sql.size() && sql[index+1]==quote) current+=sql[++index];
                else quote=0;
            }
        } else if (ch=='\'' || ch=='"') { quote=ch; current+=ch; }
        else if (ch=='$') {
            auto end=sql.find('$',index+1);
            auto tag=end==std::string::npos ? std::string() : sql.substr(index+1,end-index-1);
            if (end!=std::string::npos && tag.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")==std::string::npos) {
                dollar=sql.substr(index,end-index+1); current+=dollar; index=end;
            } else current+=ch;
        } else if (ch==';') {
            if (current.find_first_not_of(" \r\n\t")!=std::string::npos) output.push_back(current);
            current.clear();
        } else current+=ch;
    }
    if (quote || !dollar.empty()) throw std::runtime_error("unterminated_migration_literal");
    if (current.find_first_not_of(" \r\n\t")!=std::string::npos) output.push_back(current);
    return output;
}
}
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
        tx->execSqlSync("CREATE TABLE IF NOT EXISTS event_outbox (event_id UUID PRIMARY KEY,type TEXT NOT NULL,occurred_at TIMESTAMPTZ NOT NULL,actor TEXT NOT NULL,target TEXT NOT NULL,data JSONB NOT NULL)");
        for (const auto &path : paths) {
            auto name = path.filename().string();
            if (!tx->execSqlSync("SELECT name FROM schema_migrations WHERE name=$1", name).empty()) continue;
            std::ifstream file(path);
            std::ostringstream sql;
            sql << file.rdbuf();
            for (const auto &statement : statements(sql.str())) tx->execSqlSync(statement);
            tx->execSqlSync("INSERT INTO schema_migrations(name) VALUES($1)", name);
            log("info", "migration_applied", name);
        }
    });
}
}
