#include "comment-service/store.hpp"
#include "shared/service_client.hpp"

namespace lore::comments {
namespace {
void describe(Json::Value &data, const std::string &translation) {
    try {
        auto target = serviceGet("article-service", "/internal/translations/" + translation);
        data["node_slug"] = target["slug"];
        data["language"] = target["language"];
    } catch (const ApiError &) {
    }
}

void validText(const std::string &text) {
    ensure(
        !text.empty() && text.size() <= 20000 && text.find_first_not_of(" \r\n\t") != std::string::npos, 400,
        "comment_requires_1_to_20000_bytes"
    );
}
}

Store::Store(Database db, EventBus &events) : db_(std::move(db)), events_(events) {}

Json::Value Store::read(const drogon::orm::Row &row) const {
    Json::Value result;
    for (auto key : {"id", "translation_id", "parent_id", "author_id", "created_at", "edited_at"})
        result[key] = row[key].isNull() ? Json::Value() : Json::Value(row[key].as<std::string>());
    bool deleted = !row["deleted_at"].isNull();
    result["deleted"] = deleted;
    result["text"] = deleted ? Json::Value() : Json::Value(row["text"].as<std::string>());
    result["has_replies"] = row["has_replies"].as<bool>();
    return result;
}

Json::Value Store::get(const std::string &id) const {
    requireIdentifier(id);
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT c.*,
                   EXISTS(SELECT 1 FROM comments reply WHERE reply.parent_id=c.id) AS has_replies
            FROM comments c
            WHERE c.id=$1::uuid
        )sql",
        id
    );
    ensure(!rows.empty(), 404, "comment_not_found");
    return read(rows[0]);
}

Json::Value Store::list(
    const std::string &translation, const std::string &parent, const std::string &after, int limit
) const {
    requireIdentifier(translation);
    if (!parent.empty())
        requireIdentifier(parent);
    if (!after.empty()) {
        requireIdentifier(after);
        ensure(
            exists(
                db_, R"sql(
                    SELECT id
                    FROM comments
                    WHERE id=$1::uuid
                        AND translation_id=$2::uuid
                        AND parent_id IS NOT DISTINCT FROM NULLIF($3,'')::uuid
                )sql",
                after, translation, parent
            ),
            400, "invalid_comment_cursor"
        );
    }
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT c.*,
                   EXISTS(SELECT 1 FROM comments reply WHERE reply.parent_id=c.id) AS has_replies
            FROM comments c
            WHERE c.translation_id=$1::uuid
                AND c.parent_id IS NOT DISTINCT FROM NULLIF($2,'')::uuid
                AND (
                    NULLIF($3,'') IS NULL
                        OR (c.created_at, c.id)>(
                            SELECT created_at, id
                            FROM comments
                            WHERE id=NULLIF($3,'')::uuid
                        )
                )
            ORDER BY c.created_at, c.id
            LIMIT $4::int
        )sql",
        translation, parent, after, limit + 1
    );
    Json::Value result;
    result["items"] = Json::Value(Json::arrayValue);
    result["next_cursor"] = Json::Value();
    for (size_t index = 0; index < rows.size() && index < static_cast<size_t>(limit); ++index)
        result["items"].append(read(rows[index]));
    if (rows.size() > static_cast<size_t>(limit))
        result["next_cursor"] = result["items"][limit - 1]["id"];
    return result;
}

Json::Value Store::create(
    const Identity &actor, const std::string &translation, const std::string &parent, const std::string &text,
    const Json::Value &target
) {
    ensure(actor.permits("comments.write"), 403, "permission_denied");
    validText(text);
    requireIdentifier(translation);
    if (!parent.empty())
        requireIdentifier(parent);
    std::string id;
    transact(db_, [&](const Transaction &tx) {
        std::string recipient;
        if (!parent.empty()) {
            auto rows = tx->execSqlSync(
                R"sql(
                    SELECT author_id
                    FROM comments
                    WHERE id=$1::uuid
                        AND translation_id=$2::uuid
                        AND deleted_at IS NULL FOR SHARE
                )sql",
                parent, translation
            );
            ensure(!rows.empty(), 409, "parent_comment_unavailable");
            recipient = rows[0]["author_id"].as<std::string>();
        }
        id = tx->execSqlSync(
                   R"sql(
                       INSERT INTO comments(translation_id, parent_id, author_id, text)
                       VALUES($1::uuid,NULLIF($2,'')::uuid,$3::uuid,$4)
                       RETURNING id
                   )sql",
                   translation, parent, actor.id, text
        )[0]["id"]
                 .as<std::string>();
        Json::Value data;
        data["actor_role"] = actor.role;
        data["translation_id"] = translation;
        data["node_slug"] = target["slug"];
        data["language"] = target["language"];
        events_.enqueue(tx, Event::create("comment.created", actor.id, id, data));
        if (!recipient.empty() && recipient != actor.id) {
            data["recipient"] = recipient;
            data["comment_id"] = id;
            data["parent_id"] = parent;
            events_.enqueue(tx, Event::create("comment.reply.created", actor.id, id, data));
        }
    });
    return get(id);
}

Json::Value Store::edit(const Identity &actor, const std::string &id, const std::string &text) {
    validText(text);
    requireIdentifier(id);
    ensure(actor.permits("comments.write"), 403, "permission_denied");
    transact(db_, [&](const Transaction &tx) {
        auto rows = tx->execSqlSync(
            R"sql(
                SELECT author_id, translation_id
                FROM comments
                WHERE id=$1::uuid
                    AND deleted_at IS NULL
                FOR UPDATE
            )sql",
            id
        );
        ensure(!rows.empty(), 404, "comment_not_found");
        ensure(rows[0]["author_id"].as<std::string>() == actor.id, 403, "only_author_can_edit_comment");
        tx->execSqlSync("UPDATE comments SET text=$2,edited_at=now() WHERE id=$1::uuid", id, text);
        Json::Value data;
        data["actor_role"] = actor.role;
        describe(data, rows[0]["translation_id"].as<std::string>());
        events_.enqueue(tx, Event::create("comment.edited", actor.id, id, data));
    });
    return get(id);
}

void Store::erase(const Identity &actor, const std::string &id) {
    requireIdentifier(id);
    transact(db_, [&](const Transaction &tx) {
        auto rows = tx->execSqlSync(
            R"sql(
                SELECT author_id, translation_id, deleted_at
                FROM comments
                WHERE id=$1::uuid
                FOR UPDATE
            )sql",
            id
        );
        ensure(!rows.empty(), 404, "comment_not_found");
        ensure(
            rows[0]["author_id"].as<std::string>() == actor.id ||
                (roleRank(actor.role) >= 2 && actor.permits("comments.moderate")),
            403, "comment_deletion_forbidden"
        );
        if (!rows[0]["deleted_at"].isNull())
            return;
        tx->execSqlSync("UPDATE comments SET deleted_at=now() WHERE id=$1::uuid", id);
        Json::Value data;
        data["actor_role"] = actor.role;
        data["translation_id"] = rows[0]["translation_id"].as<std::string>();
        describe(data, data["translation_id"].asString());
        events_.enqueue(tx, Event::create("comment.deleted", actor.id, id, data));
    });
}
}
