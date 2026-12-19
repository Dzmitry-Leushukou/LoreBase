#include "shared/config.hpp"
#include <json/json.h>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <stdexcept>

namespace lore {
std::string env(const std::string &name, const std::string &fallback) {
    auto value = std::getenv(name.c_str());
    return value ? value : fallback;
}

int envInt(const std::string &name, int fallback) {
    auto value = env(name);
    return value.empty() ? fallback : std::stoi(value);
}

void log(const std::string &level, const std::string &action, const std::string &detail) {
    static std::mutex mutex;
    Json::Value entry;
    entry["level"] = level;
    entry["service"] = env("SERVICE_NAME");
    entry["action"] = action;
    entry["detail"] = detail;
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    std::lock_guard lock(mutex);
    std::cout << Json::writeString(writer, entry) << std::endl;
}
}
