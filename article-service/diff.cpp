#include "article-service/diff.hpp"
#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

namespace lore::articles {
namespace {
std::vector<std::string> lines(const std::string &source) {
    std::vector<std::string> result;
    size_t start = 0;
    while (start < source.size()) {
        auto end = source.find('\n', start);
        if (end == std::string::npos) {
            result.push_back(source.substr(start));
            break;
        }
        result.push_back(source.substr(start, end - start + 1));
        start = end + 1;
    }
    return result;
}

std::pair<int, int> midpoint(
    const std::vector<std::string> &a, int a0, int a1, const std::vector<std::string> &b, int b0, int b1
) {
    int n = a1 - a0, m = b1 - b0, maximum = (n + m + 1) / 2, offset = maximum + 1, length = 2 * maximum + 3;
    std::vector<int> forward(length, -1), backward(length, -1);
    forward[offset + 1] = backward[offset + 1] = 0;
    int delta = n - m, frontStart = 0, frontEnd = 0, backStart = 0, backEnd = 0;
    bool odd = delta % 2 != 0;
    for (int depth = 0; depth <= maximum; ++depth) {
        for (int k = -depth + frontStart; k <= depth - frontEnd; k += 2) {
            int slot = offset + k;
            int x = (k == -depth || (k != depth && forward[slot - 1] < forward[slot + 1]))
                        ? forward[slot + 1]
                        : forward[slot - 1] + 1;
            int y = x - k;
            while (x >= 0 && y >= 0 && x < n && y < m && a[a0 + x] == b[b0 + y]) {
                ++x;
                ++y;
            }
            forward[slot] = x;
            if (x > n)
                frontEnd += 2;
            else if (y > m)
                frontStart += 2;
            else if (odd) {
                int other = offset + delta - k;
                if (other >= 0 && other < length && backward[other] >= 0 && x >= n - backward[other])
                    return {a0 + x, b0 + y};
            }
        }
        for (int k = -depth + backStart; k <= depth - backEnd; k += 2) {
            int slot = offset + k;
            int x = (k == -depth || (k != depth && backward[slot - 1] < backward[slot + 1]))
                        ? backward[slot + 1]
                        : backward[slot - 1] + 1;
            int y = x - k;
            while (x >= 0 && y >= 0 && x < n && y < m && a[a1 - x - 1] == b[b1 - y - 1]) {
                ++x;
                ++y;
            }
            backward[slot] = x;
            if (x > n)
                backEnd += 2;
            else if (y > m)
                backStart += 2;
            else if (!odd) {
                int other = offset + delta - k;
                if (other >= 0 && other < length && forward[other] >= 0 && forward[other] >= n - x) {
                    int frontX = forward[other];
                    return {a0 + frontX, b0 + frontX - (delta - k)};
                }
            }
        }
    }
    throw std::logic_error("myers_midpoint_not_found");
}

void compare(
    const std::vector<std::string> &a, int a0, int a1, const std::vector<std::string> &b, int b0, int b1,
    std::vector<DiffLine> &result
) {
    while (a0 < a1 && b0 < b1 && a[a0] == b[b0]) {
        result.push_back({' ', a[a0++]});
        ++b0;
    }
    int suffix = 0;
    while (a0 < a1 && b0 < b1 && a[a1 - 1] == b[b1 - 1]) {
        --a1;
        --b1;
        ++suffix;
    }
    auto remove = [&] {
        for (int i = a0; i < a1; ++i)
            result.push_back({'-', a[i]});
    };
    auto insert = [&] {
        for (int i = b0; i < b1; ++i)
            result.push_back({'+', b[i]});
    };
    if (a0 == a1)
        insert();
    else if (b0 == b1)
        remove();
    else if (a1 - a0 == 1) {
        auto found = std::find(b.begin() + b0, b.begin() + b1, a[a0]);
        if (found == b.begin() + b1) {
            remove();
            insert();
        } else {
            int match = static_cast<int>(found - b.begin());
            for (int i = b0; i < match; ++i)
                result.push_back({'+', b[i]});
            result.push_back({' ', a[a0]});
            for (int i = match + 1; i < b1; ++i)
                result.push_back({'+', b[i]});
        }
    } else if (b1 - b0 == 1) {
        auto found = std::find(a.begin() + a0, a.begin() + a1, b[b0]);
        if (found == a.begin() + a1) {
            remove();
            insert();
        } else {
            int match = static_cast<int>(found - a.begin());
            for (int i = a0; i < match; ++i)
                result.push_back({'-', a[i]});
            result.push_back({' ', b[b0]});
            for (int i = match + 1; i < a1; ++i)
                result.push_back({'-', a[i]});
        }
    } else {
        bool disjoint = false;
        if ((a1 - a0) > 64 && (b1 - b0) > 64) {
            std::unordered_set<std::string_view> values;
            for (int i = a0; i < a1; ++i)
                values.insert(a[i]);
            disjoint = true;
            for (int i = b0; i < b1; ++i)
                if (values.contains(b[i])) {
                    disjoint = false;
                    break;
                }
        }
        if (disjoint) {
            remove();
            insert();
        } else {
            auto [x, y] = midpoint(a, a0, a1, b, b0, b1);
            if ((x == a0 && y == b0) || (x == a1 && y == b1))
                throw std::logic_error("myers_degenerate_split");
            compare(a, a0, x, b, b0, y, result);
            compare(a, x, a1, b, y, b1, result);
        }
    }
    for (int i = 0; i < suffix; ++i)
        result.push_back({' ', a[a1 + i]});
}
}

std::vector<DiffLine> myersDiff(const std::string &before, const std::string &after) {
    auto left = lines(before), right = lines(after);
    std::vector<DiffLine> result;
    compare(left, 0, static_cast<int>(left.size()), right, 0, static_cast<int>(right.size()), result);
    return result;
}

Json::Value diffJson(const std::string &before, const std::string &after) {
    Json::Value result(Json::arrayValue);
    int oldLine = 1, newLine = 1;
    for (const auto &line : myersDiff(before, after)) {
        Json::Value value;
        value["operation"] = line.operation == '+' ? "insert" : line.operation == '-' ? "delete" : "equal";
        value["text"] = line.text;
        value["old_line"] = line.operation == '+' ? Json::Value() : Json::Value(oldLine++);
        value["new_line"] = line.operation == '-' ? Json::Value() : Json::Value(newLine++);
        result.append(value);
    }
    return result;
}
}
