import hashlib
import json
import os
from pathlib import Path
import sys
import urllib.error
import urllib.request
import uuid

CONTENT = Path(__file__).resolve().parent / "demo" / "heroes5"
ARTICLES = [
    ("heroes-v", "heroes-of-might-and-magic", "Heroes of Might and Magic V"),
    ("heroes-v-factions", "heroes-v", "Фракции Heroes V"),
    ("light-elves", "heroes-v-factions", "Светлые эльфы — Лесной союз"),
    ("heroes-v-haven", "heroes-v-factions", "Орден Порядка"),
    ("heroes-v-inferno", "heroes-v-factions", "Инферно"),
    ("heroes-v-necropolis", "heroes-v-factions", "Некрополис"),
    ("heroes-v-dungeon", "heroes-v-factions", "Лига Теней"),
    ("heroes-v-academy", "heroes-v-factions", "Академия Волшебства"),
    ("heroes-v-fortress", "heroes-v-factions", "Северные кланы"),
    ("heroes-v-stronghold", "heroes-v-factions", "Великая Орда"),
    ("heroes-v-ashan", "heroes-v", "Асхан — мир драконов"),
    ("heroes-v-combat", "heroes-v", "Герои, развитие и тактический бой"),
    ("findan", "light-elves", "Файдан — поэт и защитник Ироллана"),
]
ENGLISH = {
    "heroes-v": "Heroes of Might and Magic V",
    "heroes-v-factions": "Factions of Heroes V",
    "light-elves": "Sylvan — the Wood Elves",
    "heroes-v-haven": "Haven",
    "heroes-v-inferno": "Inferno",
    "heroes-v-necropolis": "Necropolis",
    "heroes-v-dungeon": "Dungeon",
    "heroes-v-academy": "Academy",
    "heroes-v-fortress": "Fortress",
    "heroes-v-stronghold": "Stronghold",
    "heroes-v-ashan": "Ashan — the world of dragons",
    "heroes-v-combat": "Heroes, development and tactical combat",
    "findan": "Findan — poet and defender of Irollan",
}


def populate(client, users):
    admin = users["admin"]["access_token"]
    translator = client.account("translator", users["superadmin"])["access_token"]
    editor = client.account("bard", users["superadmin"])["access_token"]
    reviewer = users["moderator"]["access_token"]
    pending = {}
    storage_port = os.environ.get("MINIO_PORT", client.CONFIG.get("MINIO_PORT", "9000"))
    storage = "http://localhost:" + storage_port + "/article-service/public/images/"
    assets = {}
    for name in ("background", "light-elves"):
        data = (CONTENT / "assets" / (name + ".jpg")).read_bytes()
        identifier = str(
            uuid.uuid5(
                uuid.NAMESPACE_URL, "lorebase:heroes-v:" + name + ":" + hashlib.sha256(data).hexdigest()
            )
        )
        assets[name] = {"id": identifier, "data": data, "url": storage + identifier + ".jpeg"}
    changed = 0

    def publish(payload, attachments, author):
        nonlocal changed
        if author not in pending:
            pending[author] = list(client.own_items("/users/me/edits?limit=100", author))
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
                and item.get("base_version_id") == payload.get("base_version_id")
            ),
            None,
        )
        if proposal is None:
            proposal = client.checked("POST", "/proposals", payload, author, expected=201)
        for name, background in attachments:
            asset = assets[name]
            upload = client.checked(
                "POST",
                "/proposals/" + proposal["id"] + "/images",
                {"id": asset["id"], "size": len(asset["data"]), "format": "jpeg", "background": background},
                author,
            )
            request = urllib.request.Request(
                upload["url"], data=asset["data"], headers={"Content-Type": "image/jpeg"}, method="PUT"
            )
            with urllib.request.urlopen(request, timeout=30) as response:
                if response.status != 200:
                    raise RuntimeError("Cannot upload Heroes V image: " + name)
        client.take_for_review(proposal["id"], reviewer)
        resolved = client.checked(
            "POST", "/moderation/proposals/" + proposal["id"] + "/approve", {}, reviewer
        )
        if resolved["status"] != "approved":
            raise RuntimeError("Heroes V proposal was not approved: " + str(resolved))
        changed += 1

    def upsert(slug, parent, title, language="ru", background=False, author=admin):
        markdown = (
            (CONTENT / (slug + "." + language + ".md"))
            .read_text(encoding="utf-8")
            .replace("{{LIGHT_ELVES_IMAGE}}", assets["light-elves"]["url"])
        )
        status, current = client.api("GET", "/nodes/" + slug + "/translations/" + language)
        if status not in (200, 404):
            raise RuntimeError("Cannot read Heroes V article: " + str(current))
        node_status, node = client.api("GET", "/nodes/" + slug)
        if node_status not in (200, 404):
            raise RuntimeError("Cannot read Heroes V node: " + str(node))
        needs_background = background and (
            node_status != 200 or node.get("background_url") != assets["background"]["url"]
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
        attachments = []
        if needs_background:
            attachments.append(("background", True))
        if slug == "light-elves" and language == "ru":
            try:
                with urllib.request.urlopen(assets["light-elves"]["url"], timeout=15):
                    pass
            except urllib.error.HTTPError as error:
                if error.code != 404:
                    raise
                attachments.append(("light-elves", False))
        print("Heroes V: " + slug + " [" + language + "]", file=sys.stderr)
        publish(payload, attachments, author)

    upsert("heroes-of-might-and-magic", None, "Герои Меча и Магии", background=True, author=editor)
    upsert("heroes-of-might-and-magic", None, "Heroes of Might and Magic", "en", author=editor)
    for slug, parent, title in ARTICLES:
        upsert(slug, parent, title)
    for slug, parent, _ in ARTICLES:
        upsert(
            slug,
            parent,
            ENGLISH[slug],
            "en",
            author=editor if slug in ("heroes-v", "light-elves") else translator,
        )
    return {
        "published_versions": changed,
        "article": "/wiki/heroes-v/ru",
        "light_elves": "/wiki/light-elves/ru",
    }


def main():
    import seed

    seed.CONFIG = seed.load_config()
    seed.BASE_URL = os.environ.get("LORE_API_URL", "http://127.0.0.1:" + seed.CONFIG["GATEWAY_PORT"]).rstrip(
        "/"
    )
    users = seed.ensure_users()
    result = populate(seed, users)
    result["pending_proposal"] = seed.seed_pending(users)
    print(json.dumps(result))


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError) as error:
        print("Heroes V seed failed: " + str(error), file=sys.stderr)
        sys.exit(1)
