#include "shared/events.hpp"
#include <iostream>

int main() {
    try {
        lore::Config config;
        auto db = lore::connectDatabase(config.database);
        lore::EventBus events(config, db);
        std::string input;
        while (std::getline(std::cin, input))
            events.publish(lore::Event::parse(input));
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
