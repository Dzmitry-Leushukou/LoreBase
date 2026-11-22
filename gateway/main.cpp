#include "shared/http.hpp"
#include "gateway/user_proxy.hpp"
int main() {
    try {
        lore::Config config;
        auto db = lore::connectDatabase(config.database);
        lore::migrate(db, "/app/migrations/" + config.service);
        lore::EventBus events(config, db);
        lore::installGatewayRoutes();
        lore::installUserProxy();
        lore::startService(config, db);
        return 0;
    } catch (const std::exception &error) {
        lore::log("fatal", "startup_failed", error.what());
        return 1;
    }
}
