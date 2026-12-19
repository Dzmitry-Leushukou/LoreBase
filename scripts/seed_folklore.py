import hashlib
import os
from pathlib import Path
import re
import sys
import urllib.error
import urllib.request
import uuid

CONTENT = Path(__file__).resolve().parent / "demo" / "folklore"
AUTHORS = ("storyteller", "folklorist", "illustrator")
ARTICLES = [
    ("slavic-folklore", None, "Славянские сказания", "Slavic Folk Tales", "storyteller"),
    ("folk-heroes", "slavic-folklore", "Герои былин и сказок", "Heroes of epics and tales", "storyteller"),
    ("ilya-muromets", "folk-heroes", "Илья Муромец", "Ilya Muromets", "storyteller"),
    ("sadko", "folk-heroes", "Садко", "Sadko", "storyteller"),
    ("ivan-tsarevich", "folk-heroes", "Иван-царевич", "Ivan Tsarevich", "storyteller"),
    ("vasilisa-the-beautiful", "folk-heroes", "Василиса Прекрасная", "Vasilisa the Beautiful", "illustrator"),
    (
        "folk-creatures",
        "slavic-folklore",
        "Нечисть и дивные существа",
        "Spirits and wondrous creatures",
        "folklorist",
    ),
    ("baba-yaga", "folk-creatures", "Баба-Яга", "Baba Yaga", "folklorist"),
    ("koschei-the-deathless", "folk-creatures", "Кощей Бессмертный", "Koschei the Deathless", "folklorist"),
    ("leshy", "folk-creatures", "Леший", "The Leshy", "folklorist"),
    ("rusalki", "folk-creatures", "Русалки", "Rusalki", "folklorist"),
    ("firebird", "folk-creatures", "Жар-птица", "The Firebird", "illustrator"),
    ("sirin-and-alkonost", "folk-creatures", "Сирин и Алконост", "Sirin and Alkonost", "illustrator"),
    ("folk-wonders", "slavic-folklore", "Волшебные предметы", "Magical objects", "illustrator"),
    ("flying-carpet", "folk-wonders", "Ковёр-самолёт", "The flying carpet", "illustrator"),
    (
        "living-and-dead-water",
        "folk-wonders",
        "Мёртвая и живая вода",
        "The water of death and life",
        "storyteller",
    ),
]
BACKGROUND = "background"


def populate(client, users):
    sessions = {name: client.account(name, users["superadmin"]) for name in AUTHORS + ("translator",)}
    reviewer = users["moderator"]["access_token"]
    storage_port = os.environ.get("MINIO_PORT", client.CONFIG.get("MINIO_PORT", "9000"))
    storage = "http://localhost:" + storage_port + "/article-service/public/images/"
    images = {}
    for path in sorted((CONTENT / "assets").glob("*.jpg")):
        data = path.read_bytes()
        identifier = str(
            uuid.uuid5(
                uuid.NAMESPACE_URL, "lorebase:folklore:" + path.stem + ":" + hashlib.sha256(data).hexdigest()
            )
        )
        images[path.stem] = {"id": identifier, "data": data, "url": storage + identifier + ".jpeg"}
    pending = {}
    summary = {"published": 0, "avatars": 0}

    def put(url, data, content_type):
        request = urllib.request.Request(url, data=data, headers={"Content-Type": content_type}, method="PUT")
        with urllib.request.urlopen(request, timeout=30) as response:
            if response.status != 200:
                raise RuntimeError("Cannot upload folklore image")

    def stored(name):
        try:
            with urllib.request.urlopen(images[name]["url"], timeout=15):
                return True
        except urllib.error.HTTPError as error:
            if error.code == 404:
                return False
            raise

    def render(slug, language):
        text = (CONTENT / (slug + "." + language + ".md")).read_text(encoding="utf-8")
        return re.sub(r"\{\{image:([a-z0-9-]+)\}\}", lambda match: images[match.group(1)]["url"], text)

    def publish(author, payload, attachments):
        token = sessions[author]["access_token"]
        if author not in pending:
            pending[author] = list(client.own_items("/users/me/edits?limit=100", token))
        proposal = next(
            (
                item
                for item in pending[author]
                if item["status"] == "pending"
                and item["type"] == payload["type"]
                and item.get("new_text") == payload["markdown"]
                and item.get("slug") == payload.get("slug")
                and (not payload.get("node_id") or item.get("node_id") == payload["node_id"])
                and item.get("translation_id") == payload.get("translation_id")
            ),
            None,
        )
        if proposal is None:
            proposal = client.checked("POST", "/proposals", payload, token, expected=201)
        for name, background in attachments:
            image = images[name]
            upload = client.checked(
                "POST",
                "/proposals/" + proposal["id"] + "/images",
                {"id": image["id"], "size": len(image["data"]), "format": "jpeg", "background": background},
                token,
            )
            put(upload["url"], image["data"], "image/jpeg")
        client.take_for_review(proposal["id"], reviewer)
        resolved = client.checked(
            "POST", "/moderation/proposals/" + proposal["id"] + "/approve", {}, reviewer
        )
        if resolved["status"] != "approved":
            raise RuntimeError("Folklore proposal was not approved: " + str(resolved))
        summary["published"] += 1

    def upsert(slug, parent, language, title, author):
        markdown = render(slug, language)
        status, current = client.api("GET", "/nodes/" + slug + "/translations/" + language)
        if status not in (200, 404):
            raise RuntimeError("Cannot read folklore article: " + str(current))
        node_status, node = client.api("GET", "/nodes/" + slug)
        if node_status not in (200, 404):
            raise RuntimeError("Cannot read folklore node: " + str(node))
        needs_background = parent is None and (
            node_status != 200 or node.get("background_url") != images[BACKGROUND]["url"]
        )
        if (
            status == 200
            and current["title"] == title
            and current["markdown"] == markdown
            and not needs_background
        ):
            return
        payload = {"title": title, "markdown": markdown}
        if status == 200:
            payload.update(
                type="text_change", translation_id=current["translation_id"], base_version_id=current["id"]
            )
        elif node_status == 200:
            payload.update(type="new_translation", node_id=node["id"], language=language)
        else:
            payload.update(type="new_article" if parent else "new_root", slug=slug, language=language)
            if parent:
                payload["parent_id"] = client.checked("GET", "/nodes/" + parent)["id"]
        attachments = [
            (name, False) for name in images if images[name]["url"] in markdown and not stored(name)
        ]
        if needs_background:
            attachments.append((BACKGROUND, True))
        print("Folklore: " + slug + " [" + language + "]", file=sys.stderr)
        publish(author, payload, attachments)

    for name in sessions:
        token = sessions[name]["access_token"]
        if client.checked("GET", "/users/me", token=token).get("avatar_url"):
            continue
        avatar = CONTENT / "assets" / ("avatar-" + sessions[name]["user"]["login"] + ".png")
        data = avatar.read_bytes()
        upload = client.checked("POST", "/users/me/avatar", {"size": len(data), "format": "png"}, token)
        put(upload["url"], data, "image/png")
        client.checked("PATCH", "/users/me", {"avatar_key": upload["key"]}, token)
        summary["avatars"] += 1

    for slug, parent, russian, english, author in ARTICLES:
        upsert(slug, parent, "ru", russian, author)
        upsert(slug, parent, "en", english, "translator" if author == "storyteller" else author)
    return dict(summary, article="/wiki/slavic-folklore/ru")
