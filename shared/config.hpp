#pragma once
#include <string>

namespace lore {
std::string env(const std::string &name, const std::string &fallback = "");
int envInt(const std::string &name, int fallback);

struct Config {
    std::string service = env("SERVICE_NAME");
    std::string database = env("DATABASE_URL");
    std::string redis = env("REDIS_HOST", "redis");
    std::string rabbit = env("RABBITMQ_HOST", "rabbitmq");
    std::string rabbitUser = env("RABBITMQ_USER");
    std::string rabbitPassword = env("RABBITMQ_PASSWORD");
    std::string exchange = env("EVENT_EXCHANGE", "lore.events");
    int port = envInt("PORT", 8080);
};

void log(const std::string &level, const std::string &action, const std::string &detail = "");
}
