#include "shared/events.hpp"
#include <drogon/utils/Utilities.h>
#include <amqp_tcp_socket.h>
#include <chrono>
#include <stdexcept>
#include "shared/api.hpp"

namespace lore {
namespace {
void check(amqp_rpc_reply_t reply) {
    if (reply.reply_type != AMQP_RESPONSE_NORMAL)
        throw std::runtime_error("rabbitmq_rpc_failed");
}

std::string encode(const Json::Value &json) {
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    return Json::writeString(writer, json);
}
}

Json::Value Event::json() const {
    Json::Value value;
    value["id"] = id;
    value["type"] = type;
    value["time"] = time;
    value["actor"] = actor;
    value["target"] = target;
    value["data"] = data;
    return value;
}

Event Event::parse(const std::string &body) {
    Json::Value value;
    Json::CharReaderBuilder builder;
    std::string error;
    auto reader = std::unique_ptr<Json::CharReader>(builder.newCharReader());
    if (!reader->parse(body.data(), body.data() + body.size(), &value, &error))
        throw std::runtime_error("invalid_event");
    for (auto key : {"id", "type", "time", "actor", "target"})
        if (!value[key].isString())
            throw std::runtime_error("invalid_event_field");
    return {value["id"].asString(),    value["type"].asString(),   value["time"].asString(),
            value["actor"].asString(), value["target"].asString(), value["data"]};
}

Event Event::create(
    const std::string &type, const std::string &actor, const std::string &target, const Json::Value &data
) {
    return {drogon::utils::getUuid(), type, trantor::Date::now().toDbString(), actor, target, data};
}

EventBus::EventBus(Config config, Database db) : config_(std::move(config)), db_(std::move(db)) {
    publisher_ = connect();
    amqp_confirm_select(publisher_, 1);
    check(amqp_get_rpc_reply(publisher_));
    workers_.emplace_back([this] {
        while (running_) {
            bool sent = false;
            try {
                transact(db_, [&](const Transaction &tx) {
                    auto rows = tx->execSqlSync(
                        R"sql(
                            SELECT event_id, type, occurred_at, actor, target, data::text AS data
                            FROM event_outbox
                            ORDER BY occurred_at, event_id
                            FOR UPDATE SKIP LOCKED
                            LIMIT 1
                        )sql"
                    );
                    if (rows.empty())
                        return;
                    auto row = rows[0];
                    Event event{
                        row["event_id"].as<std::string>(),    row["type"].as<std::string>(),
                        row["occurred_at"].as<std::string>(), row["actor"].as<std::string>(),
                        row["target"].as<std::string>(),      parseJson(row["data"].as<std::string>())
                    };
                    publish(event);
                    tx->execSqlSync("DELETE FROM event_outbox WHERE event_id=$1::uuid", event.id);
                    sent = true;
                });
            } catch (const std::exception &error) {
                log("error", "outbox_delivery_failed", error.what());
            }
            if (!sent)
                for (int tick = 0; tick < 5 && running_; ++tick)
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    });
}

amqp_connection_state_t EventBus::connect() {
    auto connection = amqp_new_connection();
    try {
        auto socket = amqp_tcp_socket_new(connection);
        if (!socket || amqp_socket_open(socket, config_.rabbit.c_str(), 5672) != AMQP_STATUS_OK)
            throw std::runtime_error("rabbitmq_connect_failed");
        check(amqp_login(
            connection, "/", 0, 131072, 0, AMQP_SASL_METHOD_PLAIN, config_.rabbitUser.c_str(),
            config_.rabbitPassword.c_str()
        ));
        amqp_channel_open(connection, 1);
        check(amqp_get_rpc_reply(connection));
        amqp_exchange_declare(
            connection, 1, amqp_cstring_bytes(config_.exchange.c_str()), amqp_cstring_bytes("topic"), 0, 1, 0,
            0, amqp_empty_table
        );
        check(amqp_get_rpc_reply(connection));
        return connection;
    } catch (...) {
        amqp_destroy_connection(connection);
        throw;
    }
}

EventBus::~EventBus() {
    stop();
    if (publisher_)
        amqp_destroy_connection(publisher_);
}

void EventBus::stop() {
    running_ = false;
    for (auto &thread : workers_)
        if (thread.joinable())
            thread.join();
    workers_.clear();
}

void EventBus::publish(const Event &event) {
    std::lock_guard lock(mutex_);
    auto body = encode(event.json());
    amqp_basic_properties_t properties{};
    properties._flags =
        AMQP_BASIC_CONTENT_TYPE_FLAG | AMQP_BASIC_DELIVERY_MODE_FLAG | AMQP_BASIC_MESSAGE_ID_FLAG;
    properties.content_type = amqp_cstring_bytes("application/json");
    properties.delivery_mode = 2;
    properties.message_id = amqp_cstring_bytes(event.id.c_str());
    if (amqp_basic_publish(
            publisher_, 1, amqp_cstring_bytes(config_.exchange.c_str()),
            amqp_cstring_bytes(event.type.c_str()), 0, 0, &properties, amqp_cstring_bytes(body.c_str())
        ) != AMQP_STATUS_OK)
        throw std::runtime_error("event_publish_failed");
    amqp_frame_t frame;
    timeval timeout{5, 0};
    while (true) {
        if (amqp_simple_wait_frame_noblock(publisher_, &frame, &timeout) != AMQP_STATUS_OK)
            throw std::runtime_error("publish_confirmation_timeout");
        if (frame.frame_type == AMQP_FRAME_METHOD && frame.payload.method.id == AMQP_BASIC_ACK_METHOD)
            return;
        if (frame.frame_type == AMQP_FRAME_METHOD && frame.payload.method.id == AMQP_BASIC_NACK_METHOD)
            throw std::runtime_error("publish_rejected");
    }
}

void EventBus::enqueue(const Transaction &tx, const Event &event) {
    tx->execSqlSync(
        R"sql(
            INSERT INTO event_outbox(event_id, type, occurred_at, actor, target, data)
            VALUES($1::uuid, $2, $3::timestamptz, $4, $5, $6::jsonb)
            ON CONFLICT DO NOTHING
        )sql",
        event.id, event.type, event.time, event.actor, event.target, encode(event.data)
    );
}

void EventBus::subscribe(
    const std::string &queue, const std::string &pattern, Handler handler, AfterCommit afterCommit
) {
    auto connection = connect();
    amqp_queue_declare(connection, 1, amqp_cstring_bytes(queue.c_str()), 0, 1, 0, 0, amqp_empty_table);
    check(amqp_get_rpc_reply(connection));
    amqp_queue_bind(
        connection, 1, amqp_cstring_bytes(queue.c_str()), amqp_cstring_bytes(config_.exchange.c_str()),
        amqp_cstring_bytes(pattern.c_str()), amqp_empty_table
    );
    check(amqp_get_rpc_reply(connection));
    amqp_basic_qos(connection, 1, 0, 1, 0);
    check(amqp_get_rpc_reply(connection));
    amqp_basic_consume(
        connection, 1, amqp_cstring_bytes(queue.c_str()), amqp_empty_bytes, 0, 0, 0, amqp_empty_table
    );
    check(amqp_get_rpc_reply(connection));
    workers_.emplace_back([this, connection, handler = std::move(handler),
                           afterCommit = std::move(afterCommit)] {
        while (running_) {
            amqp_maybe_release_buffers(connection);
            amqp_envelope_t envelope;
            timeval timeout{0, 200000};
            auto result = amqp_consume_message(connection, &envelope, &timeout, 0);
            if (result.reply_type == AMQP_RESPONSE_LIBRARY_EXCEPTION &&
                result.library_error == AMQP_STATUS_TIMEOUT)
                continue;
            if (result.reply_type != AMQP_RESPONSE_NORMAL) {
                log("error", "event_consumer_disconnected");
                break;
            }
            try {
                auto event = Event::parse(
                    std::string(static_cast<char *>(envelope.message.body.bytes), envelope.message.body.len)
                );
                transact(db_, [&](const Transaction &tx) {
                    auto inserted = tx->execSqlSync(
                        R"sql(
                            INSERT INTO event_receipts(event_id)
                            VALUES($1::uuid)
                            ON CONFLICT DO NOTHING
                            RETURNING event_id
                        )sql",
                        event.id
                    );
                    if (!inserted.empty())
                        handler(tx, event);
                });
                if (afterCommit)
                    afterCommit(event);
                amqp_basic_ack(connection, 1, envelope.delivery_tag, 0);
            } catch (const std::exception &error) {
                log("error", "event_write_failed", error.what());
                amqp_basic_nack(connection, 1, envelope.delivery_tag, 0, 1);
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            amqp_destroy_envelope(&envelope);
        }
        amqp_destroy_connection(connection);
    });
}
}
