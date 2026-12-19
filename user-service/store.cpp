#include "user-service/store.hpp"
#include "shared/security.hpp"
#include <regex>

namespace lore::users {
namespace {
User readUser(const drogon::orm::Row &row) {
    return {
        row["id"].as<std::string>(),
        row["login"].as<std::string>(),
        row["password_hash"].as<std::string>(),
        row["role"].as<std::string>(),
        row["banned"].as<bool>(),
        row["avatar_url"].isNull() ? "" : row["avatar_url"].as<std::string>()
    };
}
}

Json::Value User::json() const {
    Json::Value value;
    value["id"] = id;
    value["login"] = login;
    value["role"] = role;
    value["banned"] = banned;
    value["avatar_url"] = avatar.empty() ? Json::Value() : Json::Value(avatar);
    return value;
}

Store::Store(Database db) : db_(std::move(db)) {}

void Store::bootstrap(const std::string &login, const std::string &password) {
    ensure(!login.empty() && password.size() >= 10, 503, "superadmin_not_configured");
    if (exists(db_, "SELECT id FROM users WHERE role_id=4 LIMIT 1"))
        return;
    auto hash = passwordHash(password);
    transact(db_, [&](const Transaction &tx) {
        tx->execSqlSync("SELECT pg_advisory_xact_lock(418025)");
        tx->execSqlSync(
            R"sql(
                INSERT INTO users(login, password_hash, role_id)
                SELECT $1, $2, 4
                WHERE NOT EXISTS(SELECT 1 FROM users WHERE role_id=4)
            )sql",
            login, hash
        );
    });
}

User Store::create(const std::string &login, const std::string &hash) {
    auto result = db_->execSqlSync(
        R"sql(
            INSERT INTO users(login, password_hash, role_id)
            VALUES($1, $2, 1)
            ON CONFLICT DO NOTHING
            RETURNING id
        )sql",
        login, hash
    );
    ensure(!result.empty(), 409, "login_already_taken");
    return byId(result[0]["id"].as<std::string>());
}

std::optional<User> Store::byLogin(const std::string &login) const {
    auto result = db_->execSqlSync(
        R"sql(
            SELECT u.*, r.name AS role
            FROM users u
            JOIN roles r ON r.id=u.role_id
            WHERE lower(u.login)=lower($1)
        )sql",
        login
    );
    if (result.empty())
        return std::nullopt;
    return readUser(result[0]);
}

User Store::byId(const std::string &id) const {
    ensure(std::regex_match(id, std::regex("[A-Fa-f0-9-]{36}")), 404, "user_not_found");
    auto result = db_->execSqlSync(
        R"sql(
            SELECT u.*, r.name AS role
            FROM users u
            JOIN roles r ON r.id=u.role_id
            WHERE u.id=$1::uuid
        )sql",
        id
    );
    ensure(!result.empty(), 404, "user_not_found");
    return readUser(result[0]);
}

Json::Value Store::permissions(const std::string &role) const {
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT p.name
            FROM permissions p
            JOIN role_permissions rp ON rp.permission_id=p.id
            JOIN roles r ON r.id=rp.role_id
            WHERE r.name=$1
            ORDER BY p.name
        )sql",
        role
    );
    Json::Value values(Json::arrayValue);
    for (const auto &row : rows)
        values.append(row["name"].as<std::string>());
    return values;
}

User Store::profile(
    const std::string &id, const std::string &login, const std::string &hash, const std::string &avatar
) {
    try {
        db_->execSqlSync(
            R"sql(
                UPDATE users
                SET login=$2, password_hash=COALESCE(NULLIF($3,''),password_hash), avatar_url=NULLIF($4,'')
                WHERE id=$1::uuid
            )sql",
            id, login, hash, avatar
        );
    } catch (const drogon::orm::UniqueViolation &) {
        throw ApiError(409, "login_already_taken");
    }
    return byId(id);
}

User Store::role(const Identity &actor, const std::string &target, const std::string &role) {
    ensure(actor.permits("roles.manage"), 403, "permission_denied");
    auto rank = roleRank(actor.role);
    auto requested = roleRank(role);
    ensure(rank >= 3 && requested > 0 && requested < rank, 403, "role_assignment_forbidden");
    byId(target);
    transact(db_, [&](const Transaction &tx) {
        auto rows = tx->execSqlSync("SELECT role_id FROM users WHERE id=$1::uuid FOR UPDATE", target);
        ensure(!rows.empty() && rows[0]["role_id"].as<int>() < rank, 403, "target_must_have_lower_role");
        tx->execSqlSync("UPDATE users SET role_id=$2::int WHERE id=$1::uuid", target, requested);
    });
    return byId(target);
}

User Store::ban(const Identity &actor, const std::string &target, bool banned) {
    ensure(actor.permits("users.ban"), 403, "permission_denied");
    auto rank = roleRank(actor.role);
    ensure(rank >= 2, 403, "ban_forbidden");
    byId(target);
    transact(db_, [&](const Transaction &tx) {
        auto rows = tx->execSqlSync("SELECT role_id FROM users WHERE id=$1::uuid FOR UPDATE", target);
        ensure(!rows.empty() && rows[0]["role_id"].as<int>() < rank, 403, "target_must_have_lower_role");
        tx->execSqlSync("UPDATE users SET banned=$2 WHERE id=$1::uuid", target, banned);
    });
    return byId(target);
}

void Store::record(const Transaction &tx, const Event &event) {
    auto rank = event.data.isObject() && event.data["actor_role"].isString()
                    ? roleRank(event.data["actor_role"].asString())
                    : 4;
    if (rank == 0)
        rank = 4;
    tx->execSqlSync(
        R"sql(
            INSERT INTO audit_log(
                event_id,
                actor_id,
                actor_role_id,
                action,
                target,
                occurred_at,
                data
            )
            VALUES($1::uuid, $2, $3::int, $4, $5, $6::timestamptz, $7::jsonb)
            ON CONFLICT DO NOTHING
        )sql",
        event.id, event.actor, rank, event.type, event.target, event.time, compactJson(event.data)
    );
}

Json::Value Store::list(const std::string &query, const std::string &after, int limit) const {
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT u.id, u.login, u.password_hash, r.name AS role, u.banned, u.avatar_url
            FROM users u
            JOIN roles r ON r.id=u.role_id
            WHERE (NULLIF($1,'') IS NULL OR strpos(lower(u.login),lower($1))>0)
                AND (NULLIF($2,'') IS NULL OR lower(u.login)>lower($2))
            ORDER BY lower(u.login)
            LIMIT $3::int
        )sql",
        query, after, limit + 1
    );
    Json::Value result;
    result["items"] = Json::Value(Json::arrayValue);
    for (size_t index = 0; index < rows.size() && index < static_cast<size_t>(limit); ++index)
        result["items"].append(readUser(rows[index]).json());
    result["next_cursor"] =
        rows.size() > static_cast<size_t>(limit) ? result["items"][limit - 1]["login"] : Json::Value();
    return result;
}

Json::Value Store::audit(const Identity &actor, const std::string &before, int limit) const {
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT a.event_id,
                   a.actor_id,
                   r.name AS actor_role,
                   a.action,
                   a.target,
                   a.occurred_at,
                   a.data::text AS data
            FROM audit_log a
            JOIN roles r ON r.id=a.actor_role_id
            WHERE (
                $1::int=4
                    OR ($1::int=1 AND a.actor_id=$2)
                    OR ($1::int IN (2, 3) AND a.actor_role_id<=$1::int)
            )
                AND (
                    NULLIF($3,'') IS NULL
                        OR (a.occurred_at, a.event_id)<(
                            SELECT occurred_at, event_id
                            FROM audit_log
                            WHERE event_id=NULLIF($3,'')::uuid
                        )
                )
            ORDER BY a.occurred_at DESC, a.event_id DESC
            LIMIT $4::int
        )sql",
        roleRank(actor.role), actor.id, before, limit
    );
    Json::Value items(Json::arrayValue);
    for (const auto &row : rows) {
        Json::Value item;
        for (auto key : {"event_id", "actor_id", "actor_role", "action", "target", "occurred_at"})
            item[key] = row[key].as<std::string>();
        item["data"] = parseJson(row["data"].as<std::string>());
        items.append(item);
    }
    Json::Value result;
    result["items"] = items;
    result["next_cursor"] =
        items.size() == static_cast<unsigned>(limit) ? items[items.size() - 1]["event_id"] : Json::Value();
    return result;
}

size_t Store::retainAudit() {
    auto days = envInt("AUDIT_RETENTION_DAYS", 180);
    ensure(days > 0, 503, "invalid_audit_retention");
    return db_
        ->execSqlSync(
            R"sql(
                DELETE FROM audit_log
                WHERE occurred_at<now()-($1::int*interval '1 day')
            )sql",
            days
        )
        .affectedRows();
}
}
