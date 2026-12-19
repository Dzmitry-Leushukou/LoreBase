#include "notification-service/store.hpp"
#include "shared/service_client.hpp"

namespace lore::notifications {
Store::Store(Database db) : db_(std::move(db)) {}

void Store::receive(const Transaction &tx, const Event &event) {
    auto recipient = event.data.get("recipient", "").asString();
    if (recipient.empty())
        return;
    tx->execSqlSync(
        R"sql(
            INSERT INTO notifications(id, recipient_id, type_id, object_id, data)
            SELECT $1::uuid, $2::uuid, id, $3, $4::jsonb
            FROM notification_types
            WHERE event_type=$5
            ON CONFLICT DO NOTHING
        )sql",
        event.id, recipient, event.target, compactJson(event.data), event.type
    );
}

Json::Value Store::read(const drogon::orm::Row &row) const {
    Json::Value result;
    for (auto key : {"id", "recipient_id", "type", "object_id", "created_at"})
        result[key] = row[key].as<std::string>();
    result["data"] = parseJson(row["data"].as<std::string>());
    result["read"] = row["is_read"].as<bool>();
    return result;
}

Json::Value Store::byEvent(const std::string &id) const {
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT n.*, t.name AS type, n.data::text AS data
            FROM notifications n
            JOIN notification_types t ON t.id=n.type_id
            WHERE n.id=$1::uuid
                AND n.deleted_at IS NULL
        )sql",
        id
    );
    return rows.empty() ? Json::Value() : read(rows[0]);
}

void Store::validateCursor(const std::string &recipient, const std::string &id) const {
    if (id.empty())
        return;
    requireIdentifier(id);
    ensure(
        exists(
            db_, R"sql(
                SELECT id
                FROM notifications
                WHERE id=$1::uuid
                    AND recipient_id=$2::uuid
            )sql",
            id, recipient
        ),
        400, "invalid_notification_cursor"
    );
}

Json::Value Store::list(const std::string &recipient, const std::string &before, int limit) const {
    validateCursor(recipient, before);
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT n.*, t.name AS type, n.data::text AS data
            FROM notifications n
            JOIN notification_types t ON t.id=n.type_id
            WHERE n.recipient_id=$1::uuid
                AND n.deleted_at IS NULL
                AND (
                    NULLIF($2,'') IS NULL
                        OR (n.created_at, n.id)<(
                            SELECT created_at, id
                            FROM notifications
                            WHERE id=NULLIF($2,'')::uuid
                        )
                )
            ORDER BY n.created_at DESC, n.id DESC
            LIMIT $3::int
        )sql",
        recipient, before, limit + 1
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

Json::Value Store::replay(const std::string &recipient, const std::string &after) const {
    validateCursor(recipient, after);
    Json::Value result(Json::arrayValue);
    if (after.empty())
        return result;
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT n.*, t.name AS type, n.data::text AS data
            FROM notifications n
            JOIN notification_types t ON t.id=n.type_id
            WHERE n.recipient_id=$1::uuid
                AND n.deleted_at IS NULL
                AND (n.created_at, n.id)>(SELECT created_at, id FROM notifications WHERE id=$2::uuid)
            ORDER BY n.created_at, n.id
        )sql",
        recipient, after
    );
    for (const auto &row : rows)
        result.append(read(row));
    return result;
}

void Store::change(const std::string &recipient, const std::string &id, bool remove) {
    requireIdentifier(id);
    auto rows = remove ? db_->execSqlSync(
                             R"sql(
                                 UPDATE notifications
                                 SET deleted_at=now()
                                 WHERE id=$1::uuid
                                     AND recipient_id=$2::uuid
                                     AND deleted_at IS NULL
                                 RETURNING id
                             )sql",
                             id, recipient
                         )
                       : db_->execSqlSync(
                             R"sql(
                                 UPDATE notifications
                                 SET is_read=true
                                 WHERE id=$1::uuid
                                     AND recipient_id=$2::uuid
                                     AND deleted_at IS NULL
                                 RETURNING id
                             )sql",
                             id, recipient
                         );
    ensure(!rows.empty(), 404, "notification_not_found");
}
}
