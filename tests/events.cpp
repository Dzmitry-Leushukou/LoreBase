#include "shared/events.hpp"
#include <drogon/utils/Utilities.h>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace lore;

void require(bool value, const std::string &message) {
    if (!value)
        throw std::runtime_error(message);
}

template <typename Predicate> void eventually(Predicate predicate) {
    for (int attempt = 0; attempt < 100; ++attempt) {
        if (predicate())
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    throw std::runtime_error("event_timeout");
}

int main() {
    try {
        Config config;
        auto db = connectDatabase(config.database);
        db->execSqlSync(
            R"sql(
                CREATE TABLE IF NOT EXISTS event_receipts(
                    event_id UUID PRIMARY KEY,
                    received_at TIMESTAMPTZ NOT NULL DEFAULT now()
                )
            )sql"
        );
        db->execSqlSync(
            R"sql(
                CREATE TABLE IF NOT EXISTS event_test_writes(event_id UUID PRIMARY KEY, value TEXT NOT NULL)
            )sql"
        );
        EventBus bus(config, db);
        auto prefix = "test." + drogon::utils::getUuid();
        std::atomic<bool> allowWrite{false};
        std::atomic<int> attempts{0};
        bus.subscribe(prefix, prefix + ".#", [&](const Transaction &tx, const Event &event) {
            ++attempts;
            tx->execSqlSync(
                "INSERT INTO event_test_writes(event_id,value) VALUES($1::uuid,$2)", event.id, event.target
            );
            if (!allowWrite)
                throw std::runtime_error("controlled_write_failure");
        });
        auto event = Event::create(prefix + ".created", "tester", "durable");
        bus.publish(event);
        eventually([&] { return attempts.load() > 0; });
        require(
            !exists(db, "SELECT * FROM event_test_writes WHERE event_id=$1::uuid", event.id),
            "failed_write_was_committed"
        );
        require(
            !exists(db, "SELECT * FROM event_receipts WHERE event_id=$1::uuid", event.id),
            "failed_write_was_acknowledged"
        );
        allowWrite = true;
        eventually([&] {
            return exists(db, "SELECT * FROM event_test_writes WHERE event_id=$1::uuid", event.id);
        });
        auto successfulAttempts = attempts.load();
        bus.publish(event);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        require(attempts.load() == successfulAttempts, "duplicate_handler_called");
        require(
            db->execSqlSync("SELECT * FROM event_test_writes WHERE event_id=$1::uuid", event.id).size() == 1,
            "duplicate_database_write"
        );
        auto queued = Event::create(prefix + ".queued", "tester", "committed_outbox");
        transact(db, [&](const Transaction &tx) { bus.enqueue(tx, queued); });
        eventually([&] {
            return exists(db, "SELECT event_id FROM event_test_writes WHERE event_id=$1::uuid", queued.id);
        });
        auto rolledBack = Event::create(prefix + ".rolled_back", "tester", "discarded");
        try {
            transact(db, [&](const Transaction &tx) {
                bus.enqueue(tx, rolledBack);
                throw std::runtime_error("rollback_outbox");
            });
        } catch (const std::runtime_error &) {
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(600));
        require(
            !exists(db, "SELECT event_id FROM event_test_writes WHERE event_id=$1::uuid", rolledBack.id),
            "rolled_back_outbox_delivered"
        );
        require(
            !exists(db, "SELECT event_id FROM event_outbox WHERE event_id=$1::uuid", rolledBack.id),
            "rolled_back_outbox_persisted"
        );
        bus.stop();
        db->execSqlSync("DELETE FROM event_test_writes WHERE event_id=$1::uuid", event.id);
        db->execSqlSync("DELETE FROM event_receipts WHERE event_id=$1::uuid", event.id);
        db->execSqlSync("DELETE FROM event_test_writes WHERE event_id=$1::uuid", queued.id);
        db->execSqlSync("DELETE FROM event_receipts WHERE event_id=$1::uuid", queued.id);
        std::cout << "PASS publish_receive duplicate_id rollback_before_ack transactional_outbox\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
