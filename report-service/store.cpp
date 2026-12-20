#include "report-service/store.hpp"
#include "shared/service_client.hpp"

namespace lore::reports {
namespace {
void requireModerator(const Identity &actor) {
    ensure(roleRank(actor.role) >= 2 && actor.permits("reports.moderate"), 403, "permission_denied");
}

Json::Value target(const std::string &type, const std::string &id) {
    requireIdentifier(id);
    auto value = serviceGet(
        type == "comment" ? "comment-service" : "article-service",
        type == "comment" ? "/internal/comments/" + id : "/internal/nodes/" + id
    );
    ensure(!value.get("deleted", false).asBool(), 409, "target_already_deleted");
    return value;
}
}

Store::Store(Database db, EventBus &events) : db_(std::move(db)), events_(events) {}

Json::Value Store::get(const Database &db, const std::string &id) const {
    requireIdentifier(id);
    auto rows = db->execSqlSync(
        R"sql(
            SELECT r.*, t.name AS type, s.name AS status
            FROM reports r
            JOIN report_types t ON t.id=r.type_id
            JOIN report_statuses s ON s.id=r.status_id
            WHERE r.id=$1::uuid
        )sql",
        id
    );
    ensure(!rows.empty(), 404, "report_not_found");
    Json::Value result;
    for (auto key :
         {"id", "type", "status", "target_id", "reporter_id", "reason", "moderator_id", "lease_until",
          "created_at", "resolved_at", "resolution_reason"})
        result[key] = rows[0][key].isNull() ? Json::Value() : Json::Value(rows[0][key].as<std::string>());
    return result;
}

void Store::emit(
    const Transaction &tx, const std::string &type, const Identity &actor, const Json::Value &report
) {
    Json::Value data;
    data["actor_role"] = actor.role;
    data["recipient"] = report["reporter_id"];
    data["report_id"] = report["id"];
    data["report_type"] = report["type"];
    data["target_id"] = report["target_id"];
    data["status"] = report["status"];
    data["reason"] = report["resolution_reason"];
    try {
        bool comment = report["type"] == "comment";
        auto details = serviceGet(
            comment ? "comment-service" : "article-service",
            (comment ? "/internal/comments/" : "/internal/nodes/") + report["target_id"].asString()
        );
        const auto &node = comment ? details["article"] : details;
        if (node.isMember("slug"))
            data["node_slug"] = node["slug"];
        if (node.isMember("language"))
            data["language"] = node["language"];
    } catch (const ApiError &) {
    }
    events_.enqueue(
        tx, Event::create(
                type, actor.id,
                type == "report.node_deletion.accepted" ? report["target_id"].asString()
                                                        : report["id"].asString(),
                data
            )
    );
}

Json::Value Store::create(const Identity &actor, const Json::Value &input) {
    ensure(actor.permits("reports.create"), 403, "permission_denied");
    ensure(input["type"].isString() && input["target_id"].isString(), 400, "report_type_and_target_required");
    auto type = input["type"].asString(), id = input["target_id"].asString();
    ensure(type == "comment" || type == "article" || type == "node_deletion", 400, "unsupported_report_type");
    ensure(!input.isMember("reason") || input["reason"].isString(), 400, "invalid_reason");
    auto reason = input.get("reason", "").asString();
    ensure(
        reason.size() <= 4000 &&
            (type != "node_deletion" || reason.find_first_not_of(" \r\n\t") != std::string::npos),
        400, "deletion_reason_required"
    );
    auto object = target(type, id);
    if (type == "node_deletion")
        ensure(!object["has_children"].asBool(), 409, "node_has_children");
    std::string reportId;
    transact(db_, [&](const Transaction &tx) {
        reportId = tx->execSqlSync(
                         R"sql(
                             INSERT INTO reports(type_id, target_id, reporter_id, reason)
                             SELECT id, $2::uuid, $3::uuid, $4
                             FROM report_types
                             WHERE name=$1
                             RETURNING id
                         )sql",
                         type, id, actor.id, reason
        )[0]["id"]
                       .as<std::string>();
        emit(tx, "report.created", actor, get(tx, reportId));
    });
    return get(db_, reportId);
}

Json::Value Store::own(const Identity &actor, const std::string &before, int limit) const {
    if (!before.empty())
        requireIdentifier(before);
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT id
            FROM reports
            WHERE reporter_id=$1::uuid
                AND (
                    NULLIF($2,'') IS NULL
                        OR (created_at, id)<(
                            SELECT created_at, id
                            FROM reports
                            WHERE id=NULLIF($2,'')::uuid
                                AND reporter_id=$1::uuid
                        )
                )
            ORDER BY created_at DESC, id DESC
            LIMIT $3::int
        )sql",
        actor.id, before, limit + 1
    );
    Json::Value result;
    result["items"] = Json::Value(Json::arrayValue);
    result["next_cursor"] = Json::Value();
    for (size_t index = 0; index < rows.size() && index < static_cast<size_t>(limit); ++index)
        result["items"].append(get(db_, rows[index]["id"].as<std::string>()));
    if (rows.size() > static_cast<size_t>(limit))
        result["next_cursor"] = result["items"][limit - 1]["id"];
    return result;
}

Json::Value Store::next(const Identity &actor) {
    requireModerator(actor);
    auto rows = db_->execSqlSync(
        R"sql(
            WITH candidate AS (
                SELECT id
                FROM reports
                WHERE status_id IN (1, 2)
                    AND (
                        lease_until IS NULL
                            OR lease_until<=now()
                            OR moderator_id=$1::uuid
                    )
                ORDER BY COALESCE(moderator_id=$1::uuid AND lease_until>now(), false) DESC, created_at, id
                FOR UPDATE SKIP LOCKED
                LIMIT 1
            ) UPDATE reports r
            SET status_id=2, moderator_id=$1::uuid, lease_until=now()+($2::int*interval '1 second')
            FROM candidate c
            WHERE r.id=c.id
            RETURNING r.id
        )sql",
        actor.id, envInt("MODERATION_LEASE_SECONDS", 1800)
    );
    return rows.empty() ? Json::Value() : get(db_, rows[0]["id"].as<std::string>());
}

Json::Value Store::resolve(const Identity &actor, const std::string &id, const Json::Value &input) {
    requireModerator(actor);
    requireIdentifier(id);
    ensure(input["accepted"].isBool(), 400, "accepted_boolean_required");
    ensure(!input.isMember("reason") || input["reason"].isString(), 400, "invalid_reason");
    auto reason = input.get("reason", "").asString();
    ensure(reason.size() <= 4000, 400, "reason_too_long");
    auto accepted = input["accepted"].asBool();
    transact(db_, [&](const Transaction &tx) {
        auto rows = tx->execSqlSync(
            R"sql(
                SELECT id
                FROM reports
                WHERE id=$1::uuid
                    AND status_id=2
                    AND moderator_id=$2::uuid
                    AND lease_until>now()
                FOR UPDATE
            )sql",
            id, actor.id
        );
        ensure(!rows.empty(), 409, "active_moderation_lease_required");
        auto report = get(tx, id);
        if (accepted && report["type"] == "node_deletion")
            ensure(
                !target("node_deletion", report["target_id"].asString())["has_children"].asBool(), 409,
                "node_has_children"
            );
        tx->execSqlSync(
            R"sql(
                UPDATE reports
                SET status_id=$2::int, resolved_at=now(), resolution_reason=$3, lease_until=NULL
                WHERE id=$1::uuid
            )sql",
            id, accepted ? 3 : 4, reason
        );
        report = get(tx, id);
        emit(tx, "report.resolved", actor, report);
        if (accepted && report["type"] == "node_deletion")
            emit(tx, "report.node_deletion.accepted", actor, report);
    });
    return get(db_, id);
}
}
