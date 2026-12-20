#include "article-service/proposals.hpp"
#include "article-service/content.hpp"
#include "article-service/diff.hpp"
#include <algorithm>
#include <regex>

namespace lore::articles {
namespace {
void uuid(const std::string &id) {
    ensure(
        std::regex_match(
            id, std::regex("[a-fA-F0-9]{8}-[a-fA-F0-9]{4}-[a-fA-F0-9]{4}-[a-fA-F0-9]{4}-[a-fA-F0-9]{12}")
        ),
        400, "invalid_identifier"
    );
}

std::string text(const Json::Value &input, const std::string &field, bool required = false) {
    ensure(!input.isMember(field) || input[field].isString(), 400, "invalid_" + field);
    auto result = input.get(field, "").asString();
    ensure(!required || !result.empty(), 400, field + "_required");
    return result;
}

bool moderates(const Identity &actor) {
    return roleRank(actor.role) >= 2 && actor.permits("content.moderate");
}

std::string pendingKey(const Json::Value &image) {
    return "pending/" + image["edit_id"].asString() + "/" + image["id"].asString() + "." +
           image["format"].asString();
}

std::string publishedKey(const Json::Value &image) {
    return "public/images/" + image["id"].asString() + "." + image["format"].asString();
}
}

Proposals::Proposals(Database db, EventBus &events) : db_(std::move(db)), events_(events) {}

Json::Value Proposals::images(const Database &db, const std::string &id) const {
    auto rows = db->execSqlSync(
        R"sql(
            SELECT i.*, f.name AS format, s.name AS status
            FROM images i
            JOIN image_formats f ON f.id=i.format_id
            JOIN image_statuses s ON s.id=i.status_id
            WHERE edit_id=$1::uuid
            ORDER BY created_at, id
        )sql",
        id
    );
    Json::Value result(Json::arrayValue);
    for (const auto &row : rows) {
        Json::Value image;
        for (auto key : {"id", "edit_id", "file_key", "format", "status"})
            image[key] = row[key].as<std::string>();
        image["size"] = Json::Int64(row["size"].as<int64_t>());
        image["url"] = row["status_id"].as<int>() == 2
                           ? storage_.publicUrl(image["file_key"].asString())
                           : storage_.signedUrl("GET", image["file_key"].asString(), true);
        image["public_url"] = storage_.publicUrl(publishedKey(image));
        result.append(image);
    }
    return result;
}

Json::Value Proposals::read(const Database &db, const std::string &id) const {
    uuid(id);
    auto rows = db->execSqlSync(
        R"sql(
            SELECT p.*,
                   t.name AS type,
                   s.name AS status,
                   l.code AS language,
                   n.id AS target_node_id,
                   n.slug AS node_slug,
                   parent.slug AS parent_slug,
                   v.markdown AS base_text
            FROM edit_proposals p
            JOIN proposal_types t ON t.id=p.type_id
            JOIN edit_statuses s ON s.id=p.status_id
            LEFT JOIN translations existing ON existing.id=p.translation_id
            LEFT JOIN languages l ON l.id=COALESCE(p.language_id, existing.language_id)
            LEFT JOIN nodes n ON n.id=COALESCE(p.node_id, existing.node_id)
                OR (p.status_id=2 AND p.slug=n.slug)
            LEFT JOIN nodes parent ON parent.id=p.target_parent_id
            LEFT JOIN versions v ON v.id=p.base_version_id
            WHERE p.id=$1::uuid
        )sql",
        id
    );
    ensure(!rows.empty(), 404, "proposal_not_found");
    auto row = rows[0];
    Json::Value result;
    for (auto key :
         {"id",
          "type",
          "status",
          "node_id",
          "node_slug",
          "translation_id",
          "base_version_id",
          "language",
          "title",
          "new_text",
          "slug",
          "target_parent_id",
          "parent_slug",
          "background_image_id",
          "author_id",
          "moderator_id",
          "lease_until",
          "resolution_reason",
          "created_at",
          "resolved_at"})
        result[key] = row[key].isNull() ? Json::Value() : Json::Value(row[key].as<std::string>());
    result["background_changed"] = row["background_changed"].as<bool>();
    result["node_id"] =
        row["target_node_id"].isNull() ? Json::Value() : Json::Value(row["target_node_id"].as<std::string>());
    result["images"] = images(db, id);
    auto before = row["base_text"].isNull() ? "" : row["base_text"].as<std::string>();
    result["diff"] = diffJson(before, result["new_text"].isNull() ? before : result["new_text"].asString());
    return result;
}

Json::Value Proposals::get(const Identity &actor, const std::string &id) const {
    uuid(id);
    auto rows = db_->execSqlSync("SELECT author_id FROM edit_proposals WHERE id=$1::uuid", id);
    ensure(!rows.empty(), 404, "proposal_not_found");
    ensure(rows[0]["author_id"].as<std::string>() == actor.id || moderates(actor), 403, "proposal_private");
    return read(db_, id);
}

void Proposals::emit(const std::string &type, const Identity &actor, const Json::Value &proposal) {
    Json::Value data;
    data["actor_role"] = actor.role;
    data["recipient"] = proposal["author_id"];
    data["proposal_id"] = proposal["id"];
    data["title"] = proposal["title"];
    data["node_id"] = proposal["node_id"];
    data["node_slug"] = proposal["node_slug"];
    data["language"] = proposal["language"];
    data["self_approval"] = type == "article.edit.approved" && proposal["author_id"] == actor.id;
    data["reason"] = proposal["resolution_reason"];
    auto target = type.starts_with("node.") ? proposal["node_id"].asString() : proposal["id"].asString();
    events_.publish(Event::create(type, actor.id, target, data));
}

Json::Value Proposals::create(const Identity &actor, const Json::Value &input) {
    ensure(actor.permits("content.propose"), 403, "permission_denied");
    auto type = text(input, "type", true);
    auto title = text(input, "title"), markdown = text(input, "markdown"), language = text(input, "language");
    auto nodeId = text(input, "node_id"), translationId = text(input, "translation_id"),
         base = text(input, "base_version_id"), parent = text(input, "parent_id"), slug = text(input, "slug");
    for (const auto &id : {nodeId, translationId, base, parent})
        if (!id.empty())
            uuid(id);
    ensure(title.size() <= 250 && markdown.size() <= 1048576, 400, "proposal_content_too_large");
    if (input.isMember("background_changed"))
        ensure(input["background_changed"].isBool(), 400, "invalid_background_changed");
    bool background = input.get("background_changed", false).asBool();
    if (type == "new_root" || type == "new_article") {
        ensure(
            !title.empty() && input.isMember("markdown") && !language.empty() && nodeId.empty() &&
                translationId.empty() && base.empty(),
            400, "invalid_new_node_proposal"
        );
        if (slug.empty())
            slug = slugFromTitle(title);
        ensure(validSlug(slug), 400, "invalid_slug");
        ensure(
            (type == "new_root" && parent.empty()) || (type == "new_article" && !parent.empty()), 400,
            "invalid_parent"
        );
    } else if (type == "new_translation") {
        ensure(
            !nodeId.empty() && !title.empty() && input.isMember("markdown") && !language.empty() &&
                slug.empty() && translationId.empty() && base.empty() && parent.empty(),
            400, "invalid_translation_proposal"
        );
    } else if (type == "text_change") {
        ensure(
            !translationId.empty() && !base.empty() && slug.empty() && parent.empty() && language.empty() &&
                (input.isMember("title") || input.isMember("markdown") || background),
            400, "invalid_text_proposal"
        );
    } else if (type == "move") {
        ensure(
            !nodeId.empty() && slug.empty() && translationId.empty() && base.empty() && language.empty() &&
                title.empty() && !input.isMember("markdown") && !background,
            400, "invalid_move_proposal"
        );
    } else
        throw ApiError(400, "unsupported_proposal_type");
    std::string id;
    try {
        transact(db_, [&](const Transaction &tx) {
            tx->execSqlSync("SELECT pg_advisory_xact_lock(hashtextextended($1,0))", actor.id);
            auto limits = tx->execSqlSync(
                R"sql(
                    SELECT count(*) FILTER(WHERE status_id=1) AS pending,
                           count(*) FILTER(
                               WHERE created_at>=date_trunc('day', now() AT TIME ZONE 'UTC') AT TIME ZONE 'UTC'
                           ) AS daily
                    FROM edit_proposals
                    WHERE author_id=$1::uuid
                )sql",
                actor.id
            );
            ensure(
                limits[0]["pending"].as<int64_t>() < envInt("MAX_PENDING_PROPOSALS", 5), 429,
                "pending_proposal_limit"
            );
            ensure(
                limits[0]["daily"].as<int64_t>() < envInt("MAX_DAILY_PROPOSALS", 20), 429,
                "daily_proposal_limit"
            );
            int typeId = type == "new_root"          ? 1
                         : type == "new_article"     ? 2
                         : type == "new_translation" ? 3
                         : type == "text_change"     ? 4
                                                     : 5;
            if (!slug.empty()) {
                tx->execSqlSync("SELECT pg_advisory_xact_lock(hashtextextended($1,1))", slug);
                ensure(
                    !exists(
                        tx, R"sql(
                            SELECT id
                            FROM nodes
                            WHERE slug=$1
                            UNION ALL
                            SELECT id
                            FROM edit_proposals
                            WHERE slug=$1
                                AND status_id=1
                        )sql",
                        slug
                    ),
                    409, "slug_already_taken"
                );
            }
            if (!translationId.empty()) {
                auto rows = tx->execSqlSync(
                    R"sql(
                        SELECT t.node_id, t.current_version_id
                        FROM translations t
                        JOIN nodes n ON n.id=t.node_id
                        WHERE t.id=$1::uuid
                            AND n.deleted_at IS NULL
                    )sql",
                    translationId
                );
                ensure(!rows.empty(), 404, "translation_not_found");
                auto actualNode = rows[0]["node_id"].as<std::string>();
                ensure(nodeId.empty() || nodeId == actualNode, 400, "translation_node_mismatch");
                nodeId = actualNode;
                auto version = tx->execSqlSync(
                    R"sql(
                        SELECT title, markdown
                        FROM versions
                        WHERE id=$1::uuid
                            AND translation_id=$2::uuid
                    )sql",
                    base, translationId
                );
                ensure(!version.empty(), 400, "invalid_base_version");
                if (!input.isMember("title"))
                    title = version[0]["title"].as<std::string>();
                if (!input.isMember("markdown"))
                    markdown = version[0]["markdown"].as<std::string>();
                ensure(!title.empty(), 400, "title_required");
            }
            if (!nodeId.empty())
                ensure(
                    exists(tx, "SELECT id FROM nodes WHERE id=$1::uuid AND deleted_at IS NULL", nodeId), 404,
                    "node_not_found"
                );
            if (!parent.empty()) {
                auto rows =
                    tx->execSqlSync("SELECT id FROM nodes WHERE id=$1::uuid AND deleted_at IS NULL", parent);
                ensure(!rows.empty(), 404, "parent_not_found");
                if (type == "move")
                    ensure(
                        !exists(
                            tx, R"sql(
                                SELECT p.id
                                FROM nodes p
                                JOIN nodes n ON n.id=$2::uuid
                                WHERE p.id=$1::uuid
                                    AND p.path <@ n.path
                            )sql",
                            parent, nodeId
                        ),
                        409, "cannot_move_into_descendant"
                    );
            }
            if (type == "move")
                ensure(
                    !exists(
                        tx, R"sql(
                            SELECT n.id
                            FROM nodes n
                            LEFT JOIN nodes p ON p.id=NULLIF($2,'')::uuid
                            WHERE n.id=$1::uuid
                                AND (
                                    (p.id IS NULL AND nlevel(n.path)=1)
                                    OR p.path=subpath(n.path,0,nlevel(n.path)-1)
                                )
                        )sql",
                        nodeId, parent
                    ),
                    409, "move_to_same_parent"
                );
            int languageId = 0;
            if (!language.empty()) {
                auto rows = tx->execSqlSync("SELECT id FROM languages WHERE code=$1", language);
                ensure(!rows.empty(), 400, "unsupported_language");
                languageId = rows[0]["id"].as<int>();
                if (type == "new_translation")
                    ensure(
                        !exists(
                            tx, R"sql(
                                SELECT id
                                FROM translations
                                WHERE node_id=$1::uuid
                                    AND language_id=$2::int
                            )sql",
                            nodeId, languageId
                        ),
                        409, "translation_already_exists"
                    );
            }
            auto safeText = sanitizeMarkdown(markdown);
            id = tx->execSqlSync(
                       R"sql(
                           INSERT INTO edit_proposals(
                               type_id,
                               node_id,
                               translation_id,
                               base_version_id,
                               language_id,
                               title,
                               new_text,
                               slug,
                               target_parent_id,
                               background_changed,
                               author_id
                           )
                           VALUES(
                               $1::int,
                               NULLIF($2,'')::uuid,
                               NULLIF($3,'')::uuid,
                               NULLIF($4,'')::uuid,
                               NULLIF($5::int,0),
                               NULLIF($6,''),
                               $7,
                               NULLIF($8,''),
                               NULLIF($9,'')::uuid,
                               $10,
                               $11::uuid
                           )
                           RETURNING id
                       )sql",
                       typeId, type == "text_change" ? std::string() : nodeId, translationId, base,
                       languageId, title, safeText, slug, parent, background, actor.id
            )[0]["id"]
                     .as<std::string>();
        });
    } catch (const drogon::orm::UniqueViolation &) {
        throw ApiError(409, "proposal_conflicts_with_pending_change");
    }
    auto proposal = read(db_, id);
    emit("article.edit.created", actor, proposal);
    return proposal;
}

Json::Value Proposals::next(const Identity &actor) {
    ensure(moderates(actor), 403, "permission_denied");
    auto rows = db_->execSqlSync(
        R"sql(
            WITH candidate AS (
                SELECT id
                FROM edit_proposals
                WHERE status_id=1
                    AND (
                        lease_until IS NULL
                            OR lease_until<=now()
                            OR moderator_id=$1::uuid
                    )
                    AND (author_id<>$1::uuid OR $2::boolean)
                ORDER BY COALESCE(moderator_id=$1::uuid AND lease_until>now(), false) DESC, created_at, id
                FOR UPDATE SKIP LOCKED
                LIMIT 1
            ) UPDATE edit_proposals p
            SET moderator_id=$1::uuid, lease_until=now()+($3::int*interval '1 second')
            FROM candidate c
            WHERE p.id=c.id
            RETURNING p.id
        )sql",
        actor.id, actor.permits("content.self_review") && roleRank(actor.role) >= 3,
        envInt("MODERATION_LEASE_SECONDS", 1800)
    );
    if (rows.empty())
        return Json::Value();
    return read(db_, rows[0]["id"].as<std::string>());
}

Json::Value Proposals::upload(const Identity &actor, const std::string &id, const Json::Value &input) {
    uuid(id);
    ensure(
        input["size"].isUInt64() && input["size"].asUInt64() > 0 &&
            input["size"].asUInt64() <= static_cast<Json::UInt64>(envInt("IMAGE_MAX_FILE_BYTES", 20971520)),
        400, "invalid_image_size"
    );
    auto format = text(input, "format", true);
    ensure(!input.isMember("background") || input["background"].isBool(), 400, "invalid_background_flag");
    bool background = input.get("background", false).asBool();
    auto imageId = input.isMember("id") ? text(input, "id", true) : drogon::utils::getUuid();
    uuid(imageId);
    auto key = "pending/" + id + "/" + imageId + "." + format;
    transact(db_, [&](const Transaction &tx) {
        auto rows = tx->execSqlSync(
            R"sql(
                SELECT author_id, status_id, type_id
                FROM edit_proposals
                WHERE id=$1::uuid
                FOR UPDATE
            )sql",
            id
        );
        ensure(!rows.empty(), 404, "proposal_not_found");
        ensure(rows[0]["author_id"].as<std::string>() == actor.id, 403, "only_author_can_upload");
        ensure(
            rows[0]["status_id"].as<int>() == 1 && rows[0]["type_id"].as<int>() != 5, 409,
            "proposal_cannot_receive_images"
        );
        auto formats = tx->execSqlSync("SELECT id FROM image_formats WHERE name=$1", format);
        ensure(!formats.empty(), 400, "unsupported_image_format");
        auto existing =
            tx->execSqlSync("SELECT edit_id,size,format_id FROM images WHERE id=$1::uuid", imageId);
        if (!existing.empty()) {
            ensure(
                existing[0]["edit_id"].as<std::string>() == id &&
                    existing[0]["size"].as<int64_t>() == static_cast<int64_t>(input["size"].asUInt64()) &&
                    existing[0]["format_id"].as<int>() == formats[0]["id"].as<int>(),
                409, "image_upload_metadata_mismatch"
            );
            tx->execSqlSync(
                R"sql(
                    UPDATE images
                    SET upload_expires_at=now()+interval '15 minutes'
                    WHERE id=$1::uuid
                )sql",
                imageId
            );
            return;
        }
        auto totals = tx->execSqlSync(
            R"sql(
                SELECT count(*) AS count, COALESCE(sum(size), 0)::bigint AS bytes
                FROM images
                WHERE edit_id=$1::uuid
            )sql",
            id
        );
        ensure(totals[0]["count"].as<int64_t>() < envInt("IMAGE_MAX_FILES", 20), 400, "image_count_limit");
        ensure(
            totals[0]["bytes"].as<int64_t>() + static_cast<int64_t>(input["size"].asUInt64()) <=
                envInt("IMAGE_MAX_EDIT_BYTES", 104857600),
            400, "edit_image_size_limit"
        );
        tx->execSqlSync(
            R"sql(
                INSERT INTO images(id, file_key, size, format_id, edit_id)
                VALUES($1::uuid, $2, $3::bigint, $4::int, $5::uuid)
            )sql",
            imageId, key, static_cast<int64_t>(input["size"].asUInt64()), formats[0]["id"].as<int>(), id
        );
        if (background)
            tx->execSqlSync(
                R"sql(
                    UPDATE edit_proposals
                    SET background_changed=TRUE, background_image_id=$2::uuid
                    WHERE id=$1::uuid
                )sql",
                id, imageId
            );
    });
    auto result = storage_.upload(key, input["size"].asUInt64(), format);
    result["id"] = imageId;
    result["preview_url"] = storage_.signedUrl("GET", key, true);
    result["public_url"] = storage_.publicUrl("public/images/" + imageId + "." + format);
    return result;
}

Json::Value Proposals::own(const Identity &actor, const std::string &before, int limit) const {
    if (!before.empty())
        uuid(before);
    auto rows = db_->execSqlSync(
        R"sql(
            SELECT id
            FROM edit_proposals
            WHERE author_id=$1::uuid
                AND (
                    NULLIF($2,'') IS NULL
                        OR (created_at, id)<(
                            SELECT created_at, id
                            FROM edit_proposals
                            WHERE id=NULLIF($2,'')::uuid
                                AND author_id=$1::uuid
                        )
                )
            ORDER BY created_at DESC, id DESC
            LIMIT $3::int
        )sql",
        actor.id, before, limit + 1
    );
    Json::Value result;
    result["items"] = Json::Value(Json::arrayValue);
    result["next_cursor"] = Json::Value();
    for (size_t index = 0; index < rows.size() && index < static_cast<size_t>(limit); ++index)
        result["items"].append(read(db_, rows[index]["id"].as<std::string>()));
    if (rows.size() > static_cast<size_t>(limit))
        result["next_cursor"] = result["items"][limit - 1]["id"];
    return result;
}

Json::Value
Proposals::decide(const Identity &actor, const std::string &id, bool approve, const Json::Value &input) {
    ensure(moderates(actor), 403, "permission_denied");
    uuid(id);
    auto reason = text(input, "reason");
    ensure(reason.size() <= 4000, 400, "reason_too_long");
    std::vector<std::string> outdated;
    std::vector<std::string> published;
    try {
        transact(db_, [&](const Transaction &tx) {
            tx->execSqlSync("SELECT pg_advisory_xact_lock(418026)");
            auto locked = tx->execSqlSync(
                R"sql(
                    SELECT id
                    FROM edit_proposals
                    WHERE id=$1::uuid
                        AND status_id=1
                        AND moderator_id=$2::uuid
                        AND lease_until>now()
                    FOR UPDATE
                )sql",
                id, actor.id
            );
            ensure(!locked.empty(), 409, "active_moderation_lease_required");
            auto proposal = read(tx, id);
            ensure(
                proposal["author_id"] != actor.id ||
                    (roleRank(actor.role) >= 3 && actor.permits("content.self_review")),
                403, "self_review_forbidden"
            );
            if (!approve) {
                tx->execSqlSync(
                    R"sql(
                        UPDATE edit_proposals
                        SET status_id=3, resolved_at=now(), resolution_reason=$2, lease_until=NULL
                        WHERE id=$1::uuid
                    )sql",
                    id, reason
                );
                return;
            }
            auto type = proposal["type"].asString();
            auto node = proposal["node_id"].isNull() ? "" : proposal["node_id"].asString();
            auto translation =
                proposal["translation_id"].isNull() ? "" : proposal["translation_id"].asString();
            auto parent =
                proposal["target_parent_id"].isNull() ? "" : proposal["target_parent_id"].asString();
            bool stale = false;
            if (!node.empty())
                stale = !exists(tx, "SELECT id FROM nodes WHERE id=$1::uuid AND deleted_at IS NULL", node);
            if (!parent.empty())
                stale = stale ||
                        !exists(tx, "SELECT id FROM nodes WHERE id=$1::uuid AND deleted_at IS NULL", parent);
            if (type == "text_change") {
                auto current = tx->execSqlSync(
                    R"sql(
                        SELECT current_version_id
                        FROM translations
                        WHERE id=$1::uuid
                        FOR UPDATE
                    )sql",
                    translation
                );
                stale = stale || current.empty() ||
                        current[0]["current_version_id"].as<std::string>() !=
                            proposal["base_version_id"].asString();
            }
            if (type == "move" && !parent.empty())
                stale = stale || exists(
                                     tx, R"sql(
                                         SELECT p.id
                                         FROM nodes p
                                         JOIN nodes n ON n.id=$2::uuid
                                         WHERE p.id=$1::uuid
                                             AND p.path <@ n.path
                                     )sql",
                                     parent, node
                                 );
            if (type == "new_translation")
                stale = stale || exists(
                                     tx, R"sql(
                                         SELECT t.id
                                         FROM translations t
                                         JOIN languages l ON l.id=t.language_id
                                         WHERE t.node_id=$1::uuid
                                             AND l.code=$2
                                     )sql",
                                     node, proposal["language"].asString()
                                 );
            if (stale) {
                tx->execSqlSync(
                    R"sql(
                        UPDATE edit_proposals
                        SET status_id=4, resolved_at=now(), lease_until=NULL
                        WHERE id=$1::uuid
                    )sql",
                    id
                );
                outdated.push_back(id);
                return;
            }
            std::vector<std::pair<Json::Value, std::string>> files;
            for (const auto &image : proposal["images"]) {
                auto content = storage_.download(image["file_key"].asString());
                ensure(
                    content.size() == image["size"].asUInt64() &&
                        imageFormat(content) == image["format"].asString(),
                    422, "invalid_image_content"
                );
                files.emplace_back(image, std::move(content));
            }
            if (type == "new_root" || type == "new_article") {
                auto slug = proposal["slug"].asString(), path = slug;
                std::replace(path.begin(), path.end(), '-', '_');
                if (!parent.empty())
                    path = tx->execSqlSync("SELECT path FROM nodes WHERE id=$1::uuid", parent)[0]["path"]
                               .as<std::string>() +
                           "." + path;
                node = tx->execSqlSync(
                             "INSERT INTO nodes(slug,path) VALUES($1,$2::ltree) RETURNING id", slug, path
                )[0]["id"]
                           .as<std::string>();
            }
            if (type == "new_root" || type == "new_article" || type == "new_translation") {
                translation = tx->execSqlSync(
                                    R"sql(
                                        INSERT INTO translations(node_id, language_id)
                                        SELECT $1::uuid, id
                                        FROM languages
                                        WHERE code=$2
                                        RETURNING id
                                    )sql",
                                    node, proposal["language"].asString()
                )[0]["id"]
                                  .as<std::string>();
            }
            if (type == "move")
                tx->execSqlSync("CALL move_node_branch($1::uuid,NULLIF($2,'')::uuid)", node, parent);
            else {
                auto markdown = proposal["new_text"].asString();
                for (const auto &image : proposal["images"]) {
                    auto from = storage_.publicUrl(image["file_key"].asString()),
                         to = storage_.publicUrl(publishedKey(image));
                    size_t at = 0;
                    while ((at = markdown.find(from, at)) != std::string::npos) {
                        markdown.replace(at, from.size(), to);
                        at += to.size();
                    }
                }
                auto version = tx->execSqlSync(
                                     R"sql(
                                         INSERT INTO versions(translation_id, title, markdown, author_id)
                                         VALUES($1::uuid, $2, $3, $4::uuid)
                                         RETURNING id
                                     )sql",
                                     translation, proposal["title"].asString(), markdown,
                                     proposal["author_id"].asString()
                )[0]["id"]
                                   .as<std::string>();
                tx->execSqlSync(
                    "UPDATE translations SET current_version_id=$2::uuid WHERE id=$1::uuid", translation,
                    version
                );
                if (proposal["background_changed"].asBool()) {
                    std::string key;
                    for (const auto &image : proposal["images"])
                        if (image["id"] == proposal["background_image_id"])
                            key = publishedKey(image);
                    ensure(
                        proposal["background_image_id"].isNull() || !key.empty(), 422,
                        "background_image_not_found"
                    );
                    tx->execSqlSync(
                        "UPDATE nodes SET background_key=NULLIF($2,'') WHERE id=$1::uuid", node, key
                    );
                }
            }
            for (const auto &[image, content] : files) {
                published.push_back(publishedKey(image));
                storage_.put(publishedKey(image), content, image["format"].asString());
                tx->execSqlSync(
                    R"sql(
                        UPDATE images
                        SET file_key=$2, status_id=2, translation_id=NULLIF($3,'')::uuid
                        WHERE id=$1::uuid
                    )sql",
                    image["id"].asString(), publishedKey(image), translation
                );
            }
            tx->execSqlSync(
                R"sql(
                    UPDATE edit_proposals
                    SET status_id=2, resolved_at=now(), lease_until=NULL
                    WHERE id=$1::uuid
                )sql",
                id
            );
            if (!translation.empty()) {
                auto siblings = tx->execSqlSync(
                    R"sql(
                        UPDATE edit_proposals
                        SET status_id=4, resolved_at=now(), lease_until=NULL
                        WHERE translation_id=$1::uuid
                            AND id<>$2::uuid
                            AND status_id=1
                        RETURNING id
                    )sql",
                    translation, id
                );
                for (const auto &row : siblings)
                    outdated.push_back(row["id"].as<std::string>());
            }
        });
    } catch (...) {
        for (const auto &key : published) {
            try {
                storage_.remove(key);
            } catch (const std::exception &error) {
                log("error", "failed_publication_cleanup", error.what());
            }
        }
        throw;
    }
    for (const auto &other : outdated)
        emit("article.edit.outdated", actor, read(db_, other));
    auto proposal = read(db_, id);
    if (proposal["status"] == "approved") {
        emit("article.edit.approved", actor, proposal);
        if (proposal["type"] == "move")
            emit("node.moved", actor, proposal);
    } else if (proposal["status"] == "rejected")
        emit("article.edit.rejected", actor, proposal);
    cleanup();
    return proposal;
}

void Proposals::cleanup() {
    transact(db_, [&](const Transaction &tx) {
        auto rows = tx->execSqlSync(
            R"sql(
                SELECT i.*,
                       f.name AS format,
                       p.status_id AS proposal_status,
                       now()>i.upload_expires_at AS expired
                FROM images i
                JOIN image_formats f ON f.id=i.format_id
                JOIN edit_proposals p ON p.id=i.edit_id
                WHERE (p.status_id<>1 OR p.created_at<now()-($1::int*interval '1 day'))
                    AND i.pending_cleaned_at IS NULL
                    AND (i.pending_checked_at IS NULL OR i.pending_checked_at<now()-interval '15 minutes')
                FOR UPDATE OF p SKIP LOCKED
            )sql",
            envInt("PENDING_IMAGE_RETENTION_DAYS", 30)
        );
        for (const auto &row : rows) {
            Json::Value image;
            for (auto key : {"id", "edit_id", "format"})
                image[key] = row[key].as<std::string>();
            try {
                storage_.remove(pendingKey(image));
                if (row["status_id"].as<int>() != 2)
                    storage_.remove(publishedKey(image));
                tx->execSqlSync(
                    R"sql(
                        UPDATE images
                        SET pending_checked_at=now(), pending_cleaned_at=CASE WHEN $2::boolean THEN now() ELSE NULL END
                        WHERE id=$1::uuid
                    )sql",
                    image["id"].asString(), row["expired"].as<bool>()
                );
            } catch (const ApiError &error) {
                log("error", "pending_image_cleanup_failed", error.what());
            }
        }
    });
}
}
