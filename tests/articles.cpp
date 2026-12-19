#include "article-service/content.hpp"
#include "article-service/diff.hpp"
#include "shared/database.hpp"
#include "shared/config.hpp"
#include <drogon/utils/Utilities.h>
#include <iostream>
#include <chrono>
#include <random>
#include <stdexcept>
using namespace lore;
using namespace lore::articles;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

int distance(const std::vector<std::string> &left, const std::vector<std::string> &right) {
    std::vector<int> row(right.size() + 1);
    for (size_t j = 0; j < row.size(); ++j)
        row[j] = j;
    for (size_t i = 1; i <= left.size(); ++i) {
        auto diagonal = row[0];
        row[0] = i;
        for (size_t j = 1; j <= right.size(); ++j) {
            auto old = row[j];
            row[j] = left[i - 1] == right[j - 1] ? diagonal : std::min(row[j] + 1, row[j - 1] + 1);
            diagonal = old;
        }
    }
    return row.back();
}

void checkDiff(const std::string &before, const std::string &after, int expected = -1) {
    std::string oldText, newText;
    int changes = 0;
    for (const auto &line : myersDiff(before, after)) {
        if (line.operation != '+')
            oldText += line.text;
        if (line.operation != '-')
            newText += line.text;
        changes += line.operation != ' ';
    }
    require(oldText == before && newText == after, "diff_does_not_reconstruct_inputs");
    if (expected >= 0)
        require(changes == expected, "diff_not_shortest");
}

int main() {
    try {
        checkDiff("same\nlast", "same\nlast", 0);
        checkDiff("", "", 0);
        checkDiff("", "a\nb\n", 2);
        checkDiff("a\nb\n", "", 2);
        checkDiff("a\nb\nc\n", "a\nx\nc\ny\n", 3);
        checkDiff("line", "line\n", 2);
        std::string large;
        for (int i = 0; i < 20000; ++i)
            large += "line " + std::to_string(i) + "\n";
        checkDiff(large, large + "another\n", 1);
        auto changed = large;
        changed.replace(changed.find("line 100\n"), 9, "changed 100\n");
        changed.replace(changed.find("line 18000\n"), 11, "changed 18000\n");
        checkDiff(large, changed, 4);
        checkDiff("", large, 20000);
        checkDiff(large, "", 20000);
        std::string replaced;
        for (int i = 0; i < 2000; ++i)
            replaced += "unrelated " + std::to_string(i) + "\n";
        checkDiff(large, replaced, 22000);
        std::mt19937 random(72);
        for (int test = 0; test < 180; ++test) {
            std::vector<std::string> a, b;
            std::string before, after;
            for (int i = random() % 12; i > 0; --i) {
                auto line = std::to_string(random() % 5) + "\n";
                a.push_back(line);
                before += line;
            }
            for (int i = random() % 12; i > 0; --i) {
                auto line = std::to_string(random() % 5) + "\n";
                b.push_back(line);
                after += line;
            }
            checkDiff(before, after, distance(a, b));
        }
        auto clean = sanitizeMarkdown(
            "# Title\n<script>alert(1)</script>\n<img src=x onerror=alert(2)>\n[[geralt]]\n"
        );
        require(
            clean.find("<script") == std::string::npos && clean.find("<img") == std::string::npos &&
                clean.find("[[geralt]]") != std::string::npos,
            "unsafe_html_survived"
        );
        require(sanitizeMarkdown(clean) == clean, "sanitizer_not_idempotent");
        require(
            slugFromTitle("Геральт из Ривии") == "geral-t-iz-rivii" ||
                slugFromTitle("Геральт из Ривии") == "geralt-iz-rivii",
            "transliteration_failed"
        );
        require(
            validSlug(slugFromTitle("你好 Мир Test 42!")) && !validSlug("unsafe/path") &&
                !validSlug("duplicate--dash"),
            "slug_validation_failed"
        );
        auto db = connectDatabase(env("DATABASE_URL"));
        require(
            db->execSqlSync(
                  R"sql(
                      SELECT count(*) AS count
                      FROM pg_proc p
                      JOIN pg_namespace n ON n.oid=p.pronamespace
                      WHERE n.nspname='public'
                          AND p.proname IN ('move_node_branch','soft_delete_node')
                          AND p.prokind='p'
                  )sql"
            )[0]["count"]
                    .as<int>() == 2,
            "stored_procedures_missing"
        );
        auto tx = db->newTransaction();
        std::vector<std::string> ids;
        for (int i = 0; i < 4; ++i)
            ids.push_back(drogon::utils::getUuid());
        auto label = "test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        auto a = label, b = label + ".child", c = label + ".child.leaf", d = label + "_other";
        for (int i = 0; i < 4; ++i)
            tx->execSqlSync(
                "INSERT INTO nodes(id,slug,path) VALUES($1::uuid,$2,$3::ltree)", ids[i], "test-" + ids[i],
                std::vector<std::string>{a, b, c, d}[i]
            );
        require(
            tx->execSqlSync("SELECT id FROM nodes WHERE path <@ $1::ltree", a).size() == 3,
            "subtree_query_failed"
        );
        require(
            tx->execSqlSync("SELECT id FROM nodes WHERE path @> $1::ltree", c).size() == 3,
            "ancestor_query_failed"
        );
        tx->execSqlSync(
            "UPDATE nodes SET background_key=$2 WHERE id=$1::uuid", ids[0],
            std::string("public/backgrounds/root.png")
        );
        require(
            tx->execSqlSync(
                  R"sql(
                      SELECT effective_background_key
                      FROM published_nodes
                      WHERE id=$1::uuid
                  )sql",
                  ids[2]
            )[0]["effective_background_key"]
                    .as<std::string>() == "public/backgrounds/root.png",
            "ancestor_background_not_inherited"
        );
        tx->execSqlSync(
            "UPDATE nodes SET background_key=$2 WHERE id=$1::uuid", ids[1],
            std::string("public/backgrounds/child.png")
        );
        require(
            tx->execSqlSync(
                  R"sql(
                      SELECT effective_background_key
                      FROM published_nodes
                      WHERE id=$1::uuid
                  )sql",
                  ids[2]
            )[0]["effective_background_key"]
                    .as<std::string>() == "public/backgrounds/child.png",
            "nearest_background_not_selected"
        );
        tx->execSqlSync(
            "UPDATE nodes SET background_key=$2 WHERE id=$1::uuid", ids[2],
            std::string("public/backgrounds/leaf.png")
        );
        require(
            tx->execSqlSync(
                  R"sql(
                      SELECT effective_background_key
                      FROM published_nodes
                      WHERE id=$1::uuid
                  )sql",
                  ids[2]
            )[0]["effective_background_key"]
                    .as<std::string>() == "public/backgrounds/leaf.png",
            "own_background_not_selected"
        );
        tx->execSqlSync(
            R"sql(
                CREATE FUNCTION pg_temp.change_slug(target UUID) RETURNS BOOLEAN LANGUAGE plpgsql AS $$
                BEGIN
                    UPDATE nodes SET slug='altered-'||target::text WHERE id=target;
                    RETURN FALSE;
                EXCEPTION WHEN OTHERS THEN
                    RETURN SQLERRM='published_slug_is_immutable';
                END;
                $$
            )sql"
        );
        require(
            tx->execSqlSync("SELECT pg_temp.change_slug($1::uuid) AS rejected", ids[0])[0]["rejected"]
                .as<bool>(),
            "published_slug_was_changed"
        );
        tx->execSqlSync("CALL move_node_branch($1::uuid,$2::uuid)", ids[1], ids[3]);
        require(
            tx->execSqlSync("SELECT id FROM nodes WHERE path <@ $1::ltree", d).size() == 3,
            "move_did_not_move_subtree"
        );
        tx->execSqlSync(
            R"sql(
                CREATE FUNCTION pg_temp.forbidden_move(moving UUID, parent UUID) RETURNS BOOLEAN LANGUAGE plpgsql AS $$
                BEGIN
                    CALL move_node_branch(moving, parent);
                    RETURN FALSE;
                EXCEPTION WHEN OTHERS THEN
                    RETURN SQLERRM='cannot_move_into_descendant';
                END;
                $$
            )sql"
        );
        require(
            tx->execSqlSync(
                  "SELECT pg_temp.forbidden_move($1::uuid,$2::uuid) AS rejected", ids[3], ids[2]
            )[0]["rejected"]
                .as<bool>(),
            "descendant_move_was_allowed"
        );
        tx->execSqlSync(
            R"sql(
                CREATE FUNCTION pg_temp.forbidden_delete(target UUID) RETURNS BOOLEAN LANGUAGE plpgsql AS $$
                BEGIN
                    CALL soft_delete_node(target);
                    RETURN FALSE;
                EXCEPTION WHEN OTHERS THEN
                    RETURN SQLERRM='node_has_children';
                END;
                $$
            )sql"
        );
        require(
            tx->execSqlSync("SELECT pg_temp.forbidden_delete($1::uuid) AS rejected", ids[3])[0]["rejected"]
                .as<bool>(),
            "parent_deletion_was_allowed"
        );
        tx->execSqlSync("CALL soft_delete_node($1::uuid)", ids[2]);
        require(
            !exists(tx, "SELECT id FROM published_nodes WHERE id=$1::uuid", ids[2]),
            "soft_deleted_node_is_public"
        );
        require(
            tx->execSqlSync("SELECT id FROM nodes WHERE id=$1::uuid AND deleted_at IS NOT NULL", ids[2])
                    .size() == 1,
            "soft_delete_removed_node"
        );
        tx->rollback();
        tx.reset();
        std::cout << "PASS myers_shortest_and_large sanitizing transliteration ltree_move_delete\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
