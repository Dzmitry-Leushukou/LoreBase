#pragma once
#include <json/json.h>
#include <string>
#include <vector>

namespace lore::articles {
struct DiffLine {
    char operation;
    std::string text;
};

std::vector<DiffLine> myersDiff(const std::string &before, const std::string &after);
Json::Value diffJson(const std::string &before, const std::string &after);
}
