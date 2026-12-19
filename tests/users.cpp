#include "user-service/store.hpp"
#include "shared/security.hpp"
#include <iostream>
using namespace lore;

void require(bool value, const std::string &message) {
    if (!value)
        throw std::runtime_error(message);
}

int main() {
    try {
        auto db = connectDatabase(env("DATABASE_URL"));
        users::Store store(db);
        auto expired = drogon::utils::getUuid();
        auto fresh = drogon::utils::getUuid();
        auto actor = drogon::utils::getUuid();
        db->execSqlSync(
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
                VALUES(
                    $1::uuid,
                    $3,
                    4,
                    'retention.test',
                    'test',
                    now()-(($4::int+1)*interval '1 day'),
                    '{}'
                ), ($2::uuid,$3,1,'retention.test','test',now(),'{}')
            )sql",
            expired, fresh, actor, envInt("AUDIT_RETENTION_DAYS", 180)
        );
        store.retainAudit();
        require(
            !exists(db, "SELECT event_id FROM audit_log WHERE event_id=$1::uuid", expired),
            "expired_superadmin_audit_survived"
        );
        require(
            exists(db, "SELECT event_id FROM audit_log WHERE event_id=$1::uuid", fresh), "fresh_audit_deleted"
        );
        db->execSqlSync("DELETE FROM audit_log WHERE actor_id=$1", actor);
        auto first = passwordHash("different-salted-password");
        auto second = passwordHash("different-salted-password");
        require(
            first != second && first.starts_with("$argon2id$") &&
                passwordMatches("different-salted-password", first) && !passwordMatches("incorrect", first),
            "password_hashing_invalid"
        );
        std::cout << "PASS retention_all_roles salted_argon2id\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
