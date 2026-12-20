#include "article-service/store.hpp"
#include "article-service/content.hpp"
#include "shared/storage.hpp"
#include <algorithm>
#include <regex>

namespace lore::articles {
namespace {
void requireUuid(const std::string &id) {
    ensure(
        std::regex_match(
            id, std::regex("[a-fA-F0-9]{8}-[a-fA-F0-9]{4}-[a-fA-F0-9]{4}-[a-fA-F0-9]{4}-[a-fA-F0-9]{12}")
        ),
        400, "invalid_identifier"
    );
}

Json::Value version(const drogon::orm::Row &row) {
    Json::Value result;
    for (auto key : {"id", "translation_id", "title", "author_id", "created_at"})
        result[key] = row[key].as<std::string>();
    result["markdown"] = row["markdown"].as<std::string>();
    return result;
}
}

Store::Store(Database db) : db_(std::move(db)) {}

Json::Value Store::internalNode(const std::string &id) const {
    requireUuid(id);
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT n.id,
                   n.slug,
                   COALESCE(
                       (
                           SELECT v.title
                           FROM translations t
                           JOIN versions v ON v.id=t.current_version_id
                           WHERE t.node_id=n.id
                           ORDER BY t.language_id
                           LIMIT 1
                       ),
                       n.slug
                   ) AS title,
                   COALESCE(
                       (
                           SELECT jsonb_object_agg(l.code, v.title)
                           FROM translations t
                           JOIN languages l ON l.id=t.language_id
                           JOIN versions v ON v.id=t.current_version_id
                           WHERE t.node_id=n.id
                       ),
                       '{}'::jsonb
                   )::text AS titles,
                   EXISTS(
                       SELECT 1
                       FROM nodes c
                       WHERE c.path <@ n.path
                           AND c.id<>n.id
                           AND c.deleted_at IS NULL
                   ) AS has_children
            FROM nodes n
            WHERE n.id=$1::uuid
                AND n.deleted_at IS NULL
        )sql",
        id
    );
    ensure(!rows.empty(), 404, "node_not_found");
    Json::Value result;
    result["id"] = id;
    result["slug"] = rows[0]["slug"].as<std::string>();
    result["title"] = rows[0]["title"].as<std::string>();
    result["titles"] = parseJson(rows[0]["titles"].as<std::string>());
    result["has_children"] = rows[0]["has_children"].as<bool>();
    return result;
}

Json::Value Store::internalTranslation(const std::string &id) const {
    requireUuid(id);
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT t.id, n.id AS node_id, n.slug, l.code AS language, v.title
            FROM translations t
            JOIN nodes n ON n.id=t.node_id
            JOIN languages l ON l.id=t.language_id
            JOIN versions v ON v.id=t.current_version_id
            WHERE t.id=$1::uuid
                AND n.deleted_at IS NULL
        )sql",
        id
    );
    ensure(!rows.empty(), 404, "translation_not_found");
    Json::Value result;
    for (auto key : {"id", "node_id", "slug", "language", "title"})
        result[key] = rows[0][key].as<std::string>();
    return result;
}

void Store::deleteRequested(const Transaction &tx, const Event &event, EventBus &events) const {
    requireUuid(event.target);
    tx->execSqlSync("SELECT pg_advisory_xact_lock(418026)");
    auto rows = tx->execSqlSync(
        R"sql(
            SELECT n.slug, EXISTS(
                SELECT 1
                FROM nodes c
                WHERE c.path <@ n.path
                    AND c.id<>n.id
                    AND c.deleted_at IS NULL
            ) AS has_children
            FROM nodes n
            WHERE n.id=$1::uuid
                AND n.deleted_at IS NULL
            FOR UPDATE
        )sql",
        event.target
    );
    if (rows.empty())
        return;
    auto data = event.data;
    data["node_slug"] = rows[0]["slug"].as<std::string>();
    if (rows[0]["has_children"].as<bool>()) {
        data["reason"] = "node_has_children";
        events.enqueue(tx, Event::create("node.deletion.rejected", event.actor, event.target, data));
        return;
    }
    tx->execSqlSync("CALL soft_delete_node($1::uuid)", event.target);
    events.enqueue(tx, Event::create("node.deleted", event.actor, event.target, data));
}

Json::Value Store::summary(const drogon::orm::Row &row, const std::string &language) const {
    Json::Value result;
    result["id"] = row["id"].as<std::string>();
    result["slug"] = row["slug"].as<std::string>();
    result["path"] = row["path"].as<std::string>();
    result["title"] = result["slug"];
    auto translations = parseJson(row["available_translations"].as<std::string>());
    result["translations"] = translations;
    result["available_languages"] = Json::Value(Json::arrayValue);
    for (const auto &entry : translations)
        result["available_languages"].append(entry["code"]);
    if (!translations.empty())
        result["title"] = translations[0]["title"];
    for (const auto &entry : translations)
        if (entry["code"] == language)
            result["title"] = entry["title"];
    result["background_url"] =
        row["effective_background_key"].isNull()
            ? Json::Value()
            : Json::Value(Storage().publicUrl(row["effective_background_key"].as<std::string>()));
    result["has_own_background"] = !row["background_key"].isNull();
    return result;
}

Json::Value Store::node(const std::string &slug, const std::string &language) const {
    auto rows = db_->execSqlSync("SELECT * FROM published_nodes WHERE slug=$1", slug);
    ensure(!rows.empty(), 404, "node_not_found");
    auto result = summary(rows[0], language);
    auto ancestors = db_->execSqlSync(
        R"sql(
            SELECT *
            FROM published_nodes
            WHERE path @> $1::ltree
            ORDER BY nlevel(path)
        )sql",
        rows[0]["path"].as<std::string>()
    );
    result["breadcrumbs"] = Json::Value(Json::arrayValue);
    for (const auto &row : ancestors)
        result["breadcrumbs"].append(summary(row, language));
    return result;
}

Json::Value Store::children(const std::string &slug, const std::string &language) const {
    Json::Value result;
    result["items"] = Json::Value(Json::arrayValue);
    if (slug.empty()) {
        auto rows = db_->execSqlSync("SELECT * FROM published_nodes WHERE nlevel(path)=1 ORDER BY slug");
        for (const auto &row : rows)
            result["items"].append(summary(row, language));
    } else {
        auto parent = node(slug, language);
        auto rows = db_->execSqlSync(
            R"sql(
                SELECT *
                FROM published_nodes
                WHERE path <@ $1::ltree
                    AND nlevel(path)=nlevel($1::ltree)+1
                ORDER BY slug
            )sql",
            parent["path"].asString()
        );
        for (const auto &row : rows)
            result["items"].append(summary(row, language));
    }
    return result;
}

Json::Value Store::tree(const std::string &language) const {
    Json::Value result;
    result["items"] = Json::Value(Json::arrayValue);
    for (const auto &row : db_->execSqlSync("SELECT * FROM published_nodes ORDER BY path"))
        result["items"].append(summary(row, language));
    return result;
}

Json::Value Store::translation(const std::string &slug, const std::string &language) const {
    auto details = node(slug, language);
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT v.*, l.code AS language, n.slug, n.id AS node_id
            FROM nodes n
            JOIN translations t ON t.node_id=n.id
            JOIN languages l ON l.id=t.language_id
            JOIN versions v ON v.id=t.current_version_id
            WHERE n.slug=$1
                AND l.code=$2
                AND n.deleted_at IS NULL
        )sql",
        slug, language
    );
    if (rows.empty()) {
        Json::Value missing = errorBody("translation_not_available");
        missing["available_languages"] = details["available_languages"];
        missing["language"] = language;
        missing["slug"] = slug;
        return missing;
    }
    auto result = version(rows[0]);
    result["node_id"] = rows[0]["node_id"].as<std::string>();
    result["slug"] = slug;
    result["language"] = language;
    result["available_languages"] = details["available_languages"];
    result["background_url"] = details["background_url"];
    return result;
}

Json::Value Store::history(
    const std::string &slug, const std::string &language, const std::string &before, int limit
) const {
    auto current = translation(slug, language);
    if (current.isMember("error"))
        return current;
    if (!before.empty())
        requireUuid(before);
    auto translationId = current["translation_id"].asString();
    if (!before.empty())
        ensure(
            exists(
                db_, "SELECT id FROM versions WHERE id=$1::uuid AND translation_id=$2::uuid", before,
                translationId
            ),
            400, "invalid_history_cursor"
        );
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT id, translation_id, title, markdown, author_id, created_at
            FROM versions
            WHERE translation_id=$1::uuid
                AND (
                    NULLIF($2,'') IS NULL
                        OR (created_at, id)<(
                            SELECT created_at, id
                            FROM versions
                            WHERE id=NULLIF($2,'')::uuid
                        )
                )
            ORDER BY created_at DESC, id DESC
            LIMIT $3::int
        )sql",
        translationId, before, limit + 1
    );
    Json::Value result;
    result["items"] = Json::Value(Json::arrayValue);
    result["next_cursor"] = Json::Value();
    for (size_t index = 0; index < rows.size() && index < static_cast<size_t>(limit); ++index)
        result["items"].append(version(rows[index]));
    if (rows.size() > static_cast<size_t>(limit))
        result["next_cursor"] = result["items"][limit - 1]["id"];
    result["current_version_id"] = current["id"];
    return result;
}

Json::Value Store::diff(const std::string &before, const std::string &after) const {
    requireUuid(before);
    requireUuid(after);
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT v.*
            FROM versions v
            JOIN translations t ON t.id=v.translation_id
            JOIN nodes n ON n.id=t.node_id
            WHERE v.id IN ($1::uuid, $2::uuid)
                AND n.deleted_at IS NULL
        )sql",
        before, after
    );
    Json::Value left, right;
    for (const auto &row : rows) {
        auto value = version(row);
        if (value["id"] == before)
            left = value;
        if (value["id"] == after)
            right = value;
    }
    ensure(!left.isNull() && !right.isNull(), 404, "version_not_found");
    ensure(
        left["translation_id"] == right["translation_id"], 400, "versions_belong_to_different_translations"
    );
    Json::Value result;
    result["from"] = left;
    result["to"] = right;
    try {
        result["lines"] = diffJson(left["markdown"].asString(), right["markdown"].asString());
    } catch (const std::length_error &) {
        throw ApiError(422, "diff_too_complex");
    }
    return result;
}

Json::Value Store::search(
    const std::string &query, const std::string &language, const std::string &branch, int offset, int limit
) const {
    if (!language.empty())
        ensure(exists(db_, "SELECT id FROM languages WHERE code=$1", language), 400, "unsupported_language");
    std::string path;
    if (!branch.empty())
        path = node(branch, language.empty() ? std::string("en") : language)["path"].asString();
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT n.id AS node_id,
                   n.slug,
                   t.id AS translation_id,
                   v.id AS version_id,
                   v.title,
                   l.code AS language,
                   ts_headline(
                       l.search_config,
                       regexp_replace(
                           regexp_replace(
                               regexp_replace(
                                   regexp_replace(v.markdown, '^\s*#[^\n]*', ''),
                                   '!\[[^]]*\]\([^)]*\)',
                                   ' ',
                                   'g'
                               ),
                               '\[([^]]*)\]\([^)]*\)',
                               '\1',
                               'g'
                           ),
                           '\[\[(?:[^]|]*\|)?([^]]*)\]\]',
                           '\1',
                           'g'
                       ),
                       websearch_to_tsquery(l.search_config, $1),
                       'StartSel=«HL»,StopSel=«/HL»,MaxWords=36,MinWords=12'
                   ) AS excerpt,
                   ts_rank_cd(t.search_vector, websearch_to_tsquery(l.search_config, $1)) AS rank
            FROM translations t
            JOIN languages l ON l.id=t.language_id
            JOIN versions v ON v.id=t.current_version_id
            JOIN nodes n ON n.id=t.node_id
            WHERE n.deleted_at IS NULL
                AND (NULLIF($2,'') IS NULL OR l.code=$2)
                AND t.search_vector @@ websearch_to_tsquery(l.search_config, $1)
                AND (NULLIF($3,'') IS NULL OR n.path <@ NULLIF($3,'')::ltree)
            ORDER BY rank DESC, n.slug
            LIMIT $4::int
            OFFSET $5::int
        )sql",
        query, language, path, limit + 1, offset
    );
    Json::Value result;
    result["items"] = Json::Value(Json::arrayValue);
    for (size_t index = 0; index < rows.size() && index < static_cast<size_t>(limit); ++index) {
        Json::Value item;
        for (auto key : {"node_id", "slug", "translation_id", "version_id", "title", "language", "excerpt"})
            item[key] = rows[index][key].as<std::string>();
        result["items"].append(item);
    }
    result["has_more"] = rows.size() > static_cast<size_t>(limit);
    result["offset"] = offset;
    return result;
}
}
