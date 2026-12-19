#pragma once
#include "shared/api.hpp"
#include "article-service/diff.hpp"

namespace lore::articles {
class Store {
public:
    explicit Store(Database db);
    Json::Value internalNode(const std::string &id) const;
    Json::Value internalTranslation(const std::string &id) const;
    void deleteRequested(const Transaction &tx, const Event &event, EventBus &events) const;
    Json::Value node(const std::string &slug, const std::string &language) const;
    Json::Value children(const std::string &slug, const std::string &language) const;
    Json::Value tree(const std::string &language) const;
    Json::Value translation(const std::string &slug, const std::string &language) const;
    Json::Value
    history(const std::string &slug, const std::string &language, const std::string &before, int limit) const;
    Json::Value diff(const std::string &before, const std::string &after) const;
    Json::Value search(
        const std::string &query, const std::string &language, const std::string &branch, int offset,
        int limit
    ) const;

private:
    Json::Value summary(const drogon::orm::Row &row, const std::string &language) const;
    Database db_;
};
}
