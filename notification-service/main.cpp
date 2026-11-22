#include "shared/http.hpp"
#include "notification-service/service.hpp"
int main() {
    try {
        lore::Config config;
        auto db = lore::connectDatabase(config.database);
        lore::migrate(db, "/app/migrations/" + config.service);
        lore::EventBus events(config, db);
        lore::notifications::Service notifications(db,events);
        notifications.install();
        lore::startService(config, db);
        events.stop();
        return 0;
    } catch (const std::exception &error) {
        lore::log("fatal", "startup_failed", error.what());
        return 1;
    }
}
