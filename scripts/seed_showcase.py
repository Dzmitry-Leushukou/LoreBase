import hashlib
import json
import os
from pathlib import Path
import re
import sys
import urllib.error
import urllib.request
import uuid

CONTENT = Path(__file__).resolve().parent / "demo" / "showcase"
AUTHORS = ("cartographer", "chronicler", "bard", "tidewarden")

ARTICLES = [
    (
        "witcher-places",
        "the-witcher",
        None,
        [("en", "Places of the Continent", ["cartographer"]), ("ru", "Места Континента", ["cartographer"])],
    ),
    ("kaer-morhen", "geralt-of-rivia", None, [("en", "Kaer Morhen", ["user", "chronicler"])]),
    (
        "yennefer-of-vengerberg",
        "witcher-characters",
        None,
        [
            ("en", "Yennefer of Vengerberg", ["chronicler", "bard"]),
            ("ru", "Йеннифэр из Венгерберга", ["chronicler"]),
        ],
    ),
    (
        "cirilla",
        "witcher-characters",
        None,
        [("en", "Cirilla Fiona Elen Riannon", ["bard"]), ("ru", "Цирилла Фиона Элен Рианнон", ["bard"])],
    ),
    (
        "witcher-signs",
        "the-witcher",
        None,
        [("en", "Witcher Signs", ["chronicler"]), ("ru", "Ведьмачьи Знаки", ["chronicler"])],
    ),
    (
        "witcher-bestiary",
        "the-witcher",
        None,
        [("ru", "Бестиарий", ["cartographer"]), ("en", "Bestiary", ["cartographer"])],
    ),
    (
        "ashen-archipelago",
        None,
        "archipelago-background",
        [("ru", "Пепельный архипелаг", ["admin"]), ("en", "The Ashen Archipelago", ["admin"])],
    ),
    (
        "archipelago-isles",
        "ashen-archipelago",
        None,
        [
            ("ru", "Острова архипелага", ["cartographer"]),
            ("en", "Isles of the Archipelago", ["cartographer"]),
        ],
    ),
    (
        "isle-of-embers",
        "archipelago-isles",
        None,
        [("ru", "Остров Углей", ["cartographer"]), ("en", "Isle of Embers", ["cartographer"])],
    ),
    (
        "glass-harbor",
        "archipelago-isles",
        None,
        [("ru", "Стеклянная гавань", ["tidewarden", "chronicler"]), ("en", "Glass Harbor", ["tidewarden"])],
    ),
    (
        "archipelago-peoples",
        "ashen-archipelago",
        None,
        [("ru", "Народы архипелага", ["chronicler"]), ("en", "Peoples of the Archipelago", ["chronicler"])],
    ),
    (
        "tide-wardens",
        "archipelago-peoples",
        None,
        [("ru", "Хранители приливов", ["tidewarden"]), ("en", "Tide Wardens", ["tidewarden"])],
    ),
    (
        "lantern-guild",
        "archipelago-peoples",
        None,
        [("ru", "Гильдия фонарщиков", ["bard"]), ("en", "The Lantern Guild", ["bard", "cartographer"])],
    ),
    (
        "captain-ilsa-varn",
        "archipelago-peoples",
        None,
        [("ru", "Капитан Ильза Варн", ["bard"]), ("en", "Captain Ilsa Varn", ["bard"])],
    ),
    (
        "drowned-crown",
        "ashen-archipelago",
        None,
        [("ru", "Утонувшая корона", ["chronicler"]), ("en", "The Drowned Crown", ["chronicler"])],
    ),
    (
        "archipelago-chronicle",
        "ashen-archipelago",
        None,
        [
            ("ru", "Хроника архипелага", ["chronicler", "tidewarden", "cartographer"]),
            ("en", "Chronicle of the Archipelago", ["chronicler", "tidewarden", "cartographer"]),
        ],
    ),
]

REJECTED_NOTE = "Ильза Варн — дочь последней Стеклянной королевы."
COMPETING_NOTE = "The guild also trains lamplighters for ships, not only for harbors."
PENDING_NOTE = "Saltmere has started to export pumice as well as salt."
DUPLICATE_REASON = "Дубликат статьи «Остров Углей»: всё уже описано там."
SPAM = "Продам карту к короне, недорого! Пишите в личные сообщения."
RUDE = "Это всё выдумки фонарщиков, ничего этого не было."

DISCUSSIONS = [
    (
        "yennefer-of-vengerberg",
        "en",
        [
            (
                "chronicler",
                "Which book introduces Yennefer best?",
                [
                    (
                        "bard",
                        'Sword of Destiny, especially "The Bounds of Reason".',
                        [
                            ("chronicler", "Agreed, I added that to the article.", []),
                        ],
                    ),
                    ("moderator", "The Last Wish has her first appearance, but it is a short one.", []),
                ],
            ),
            ("cartographer", "Lilac and gooseberries is such a good detail.", []),
        ],
    ),
    (
        "yennefer-of-vengerberg",
        "ru",
        [
            (
                "bard",
                "Почему в статье ничего нет про единорога?",
                [
                    ("chronicler", "Это отдельная история, лучше сделать для неё свою статью.", []),
                ],
            ),
        ],
    ),
    (
        "witcher-signs",
        "en",
        [
            (
                "user",
                "Which Sign is the most useful in practice?",
                [
                    (
                        "moderator",
                        "Quen. A shield that absorbs one heavy blow saves more lives than any fireball.",
                        [
                            ("bard", "Yrden users would like a word.", []),
                        ],
                    ),
                ],
            ),
        ],
    ),
    (
        "glass-harbor",
        "ru",
        [
            (
                "tidewarden",
                "Три удара колокола — правда ли, что это про существ под водой?",
                [
                    (
                        "cartographer",
                        "Да, но за последние сто лет так звонили всего дважды.",
                        [
                            ("tidewarden", "Один из этих разов я помню. Никто не спал до утра.", []),
                        ],
                    ),
                ],
            ),
            ("user", "Купол виден даже с Серой Стражи?", []),
        ],
    ),
    (
        "captain-ilsa-varn",
        "ru",
        [
            (
                "chronicler",
                "Где-нибудь записано, когда «Серая цапля» спущена на воду?",
                [
                    ("bard", "В журналах верфи Солёного Плёса, если они уцелели.", []),
                ],
            ),
            ("bard", SPAM, []),
            ("cartographer", RUDE, []),
        ],
    ),
    (
        "ashen-archipelago",
        "en",
        [
            (
                "tidewarden",
                "Welcome aboard! Start with the Isles, then read the Chronicle.",
                [
                    (
                        "user",
                        "Thanks! Is there a map of the trade route?",
                        [
                            ("cartographer", "Yes, on the Isles page. I will add more reefs soon.", []),
                        ],
                    ),
                ],
            ),
        ],
    ),
    (
        "archipelago-chronicle",
        "ru",
        [
            (
                "chronicler",
                "Третья эпоха ещё не описана, предлагайте свои версии.",
                [
                    ("user", "Может, третья эпоха начинается с того, что корону нашли?", []),
                ],
            ),
        ],
    ),
]


def render(slug, language, revision, urls):
    text = (CONTENT / (slug + "." + language + ".md")).read_text(encoding="utf-8")

    def keep(match):
        return match.group(2) if int(match.group(1)) <= revision else ""

    text = re.sub(r"<!-- rev:(\d+) -->(.*?)<!-- /rev -->", keep, text, flags=re.S)
    text = re.sub(r"\{\{image:([a-z0-9-]+)\}\}", lambda match: urls[match.group(1)], text)
    return re.sub(r"\n{3,}", "\n\n", text).strip() + "\n"


def populate(client, users):
    sessions = dict(users)
    for name in AUTHORS:
        login = "demo_" + name
        status, body = client.api(
            "POST", "/auth/register", {"login": login, "password": client.CONFIG["DEMO_PASSWORD"]}
        )
        if status not in (201, 409):
            raise RuntimeError("Cannot prepare demo account " + login + ": " + str(body))
        sessions[name] = client.sign_in(login, client.CONFIG["DEMO_PASSWORD"])
    demo_ids = {session["user"]["id"] for session in sessions.values()}
    reviewer = sessions["moderator"]
    storage_port = os.environ.get("MINIO_PORT", client.CONFIG.get("MINIO_PORT", "9000"))
    storage = "http://localhost:" + storage_port + "/article-service/public/images/"
    images = {}
    for path in sorted((CONTENT / "assets").glob("*.jpg")):
        data = path.read_bytes()
        identifier = str(
            uuid.uuid5(
                uuid.NAMESPACE_URL, "lorebase:showcase:" + path.stem + ":" + hashlib.sha256(data).hexdigest()
            )
        )
        images[path.stem] = {"id": identifier, "data": data, "url": storage + identifier + ".jpeg"}
    urls = {name: image["url"] for name, image in images.items()}
    summary = {
        "published": 0,
        "rejected": 0,
        "outdated": 0,
        "pending": 0,
        "comments": 0,
        "reports": 0,
        "avatars": 0,
    }

    def token(account):
        return sessions[account]["access_token"]

    def published(name):
        try:
            with urllib.request.urlopen(images[name]["url"], timeout=15):
                return True
        except urllib.error.HTTPError as error:
            if error.code == 404:
                return False
            raise

    def put(url, data, content_type):
        request = urllib.request.Request(url, data=data, headers={"Content-Type": content_type}, method="PUT")
        with urllib.request.urlopen(request, timeout=30) as response:
            if response.status != 200:
                raise RuntimeError("Cannot upload demo image")

    def own(account, path):
        return list(client.own_items(path, token(account)))

    def matches(item, payload):
        return (
            item["status"] == "pending"
            and item["type"] == payload["type"]
            and (item.get("new_text") or "") == (payload.get("markdown") or item.get("new_text") or "")
            and item.get("slug") == payload.get("slug")
            and item.get("translation_id") == payload.get("translation_id")
            and (not payload.get("node_id") or item.get("node_id") == payload["node_id"])
        )

    def submit(account, payload, attachments=()):
        proposal = next(
            (item for item in own(account, "/users/me/edits?limit=100") if matches(item, payload)), None
        )
        if proposal is None:
            proposal = client.checked("POST", "/proposals", payload, token(account), expected=201)
            proposal["created"] = True
        for name, background in attachments:
            image = images[name]
            upload = client.checked(
                "POST",
                "/proposals/" + proposal["id"] + "/images",
                {"id": image["id"], "size": len(image["data"]), "format": "jpeg", "background": background},
                token(account),
            )
            put(upload["url"], image["data"], "image/jpeg")
        return proposal

    held = set()

    def next_item(kind):
        status, item = client.api("POST", "/moderation/" + kind + "/next", {}, reviewer["access_token"])
        if status == 204:
            return None
        if status != 200:
            raise RuntimeError("Cannot take the next demo " + kind + " item: " + str(item))
        return item

    def lease(proposal):
        current = client.checked("GET", "/proposals/" + proposal["id"], token=reviewer["access_token"])
        if (
            current.get("moderator_id") == reviewer["user"]["id"]
            and current.get("lease_until")
            and current["status"] == "pending"
        ):
            return
        while True:
            leased = next_item("proposals")
            if not leased:
                raise RuntimeError("Demo proposal is reserved by another moderator: " + proposal["id"])
            if leased["id"] == proposal["id"]:
                return
            if leased["id"] in held:
                continue
            if leased["author_id"] not in demo_ids:
                raise RuntimeError("Finish the existing moderation item and rerun: " + leased["id"])
            client.checked(
                "POST", "/moderation/proposals/" + leased["id"] + "/approve", {}, reviewer["access_token"]
            )

    def decide(proposal, approve=True, reason=""):
        lease(proposal)
        action = "approve" if approve else "reject"
        resolved = client.checked(
            "POST",
            "/moderation/proposals/" + proposal["id"] + "/" + action,
            {"reason": reason},
            reviewer["access_token"],
        )
        summary[
            {"approved": "published", "rejected": "rejected", "outdated": "outdated"}[resolved["status"]]
        ] += 1
        return resolved

    def missing_images(markdown):
        return [(name, False) for name in images if images[name]["url"] in markdown and not published(name)]

    def translation(slug, language):
        status, current = client.api("GET", "/nodes/" + slug + "/translations/" + language)
        if status == 404:
            return None
        if status != 200:
            raise RuntimeError("Cannot read demo article: " + str(current))
        return current

    def ensure(slug, parent, background, language, title, authors, upto=None):
        renders = [render(slug, language, index + 1, urls) for index in range(len(authors))]
        current = translation(slug, language)
        if current is None:
            node_status, node = client.api("GET", "/nodes/" + slug)
            payload = {"language": language, "title": title, "markdown": renders[0]}
            attachments = missing_images(renders[0])
            if node_status == 200:
                payload.update(type="new_translation", node_id=node["id"])
            else:
                payload.update(type="new_article" if parent else "new_root", slug=slug)
                if parent:
                    payload["parent_id"] = client.checked("GET", "/nodes/" + parent)["id"]
                if background:
                    attachments.append((background, True))
            print("Showcase: " + slug + " [" + language + "]", file=sys.stderr)
            decide(submit(authors[0], payload, attachments))
            current = translation(slug, language)
        if current["markdown"] not in renders:
            return
        last = len(renders) if upto is None else upto
        for index in range(renders.index(current["markdown"]) + 1, last):
            payload = {
                "type": "text_change",
                "translation_id": current["translation_id"],
                "base_version_id": current["id"],
                "markdown": renders[index],
            }
            print("Showcase: " + slug + " [" + language + "] v" + str(index + 1), file=sys.stderr)
            decide(submit(authors[index], payload, missing_images(renders[index])))
            current = translation(slug, language)

    for name in ("user", "moderator", "admin") + AUTHORS:
        profile = client.checked("GET", "/users/me", token=token(name))
        if profile.get("avatar_url"):
            continue
        data = (CONTENT / "assets" / ("avatar-" + sessions[name]["user"]["login"] + ".png")).read_bytes()
        upload = client.checked("POST", "/users/me/avatar", {"size": len(data), "format": "png"}, token(name))
        put(upload["url"], data, "image/png")
        client.checked("PATCH", "/users/me", {"avatar_key": upload["key"]}, token(name))
        summary["avatars"] += 1

    witcher = client.checked("GET", "/nodes/the-witcher")
    if witcher.get("background_url") != images["witcher-background"]["url"]:
        current = translation("the-witcher", "ru")
        print("Showcase: the-witcher background", file=sys.stderr)
        decide(
            submit(
                "admin",
                {
                    "type": "text_change",
                    "translation_id": current["translation_id"],
                    "base_version_id": current["id"],
                    "background_changed": True,
                },
                [("witcher-background", True)],
            )
        )

    for slug, parent, background, languages in ARTICLES:
        for language, title, authors in languages:
            if slug == "lantern-guild" and language == "en":
                ensure(slug, parent, background, language, title, authors, upto=1)
                current = translation(slug, language)
                edits = own("bard", "/users/me/edits?limit=100")
                if current["markdown"] == render(slug, language, 1, urls) and not any(
                    COMPETING_NOTE in (item.get("new_text") or "") for item in edits
                ):
                    competing = submit(
                        "bard",
                        {
                            "type": "text_change",
                            "translation_id": current["translation_id"],
                            "base_version_id": current["id"],
                            "markdown": current["markdown"] + "\n" + COMPETING_NOTE + "\n",
                        },
                    )
                    held.add(competing["id"])
                    ensure(slug, parent, background, language, title, authors)
                    decide(competing)
            ensure(slug, parent, background, language, title, authors)

    kaer = client.checked("GET", "/nodes/kaer-morhen")
    if kaer["breadcrumbs"][-2]["slug"] != "witcher-places":
        print("Showcase: move kaer-morhen", file=sys.stderr)
        target = client.checked("GET", "/nodes/witcher-places")["id"]
        decide(submit("cartographer", {"type": "move", "node_id": kaer["id"], "parent_id": target}))

    captain = translation("captain-ilsa-varn", "ru")
    if not any(
        REJECTED_NOTE in (item.get("new_text") or "") for item in own("user", "/users/me/edits?limit=100")
    ):
        proposal = submit(
            "user",
            {
                "type": "text_change",
                "translation_id": captain["translation_id"],
                "base_version_id": captain["id"],
                "markdown": captain["markdown"] + "\n" + REJECTED_NOTE + "\n",
            },
        )
        decide(
            proposal,
            approve=False,
            reason="Нет источника: в хронике у последней королевы не было детей. Добавьте ссылку и предложите правку снова.",
        )

    def lease_report(report_id):
        while True:
            leased = next_item("reports")
            if not leased:
                raise RuntimeError("Demo report is reserved by another moderator: " + report_id)
            if leased["id"] == report_id:
                return
            if leased["reporter_id"] not in demo_ids:
                raise RuntimeError("Finish the existing report and rerun: " + leased["id"])
            client.checked(
                "POST",
                "/moderation/reports/" + leased["id"] + "/resolve",
                {"accepted": False, "reason": "Closed while refreshing demo data."},
                reviewer["access_token"],
            )

    def report(account, kind, target, reason, outcome=None, resolution=""):
        existing = next(
            (item for item in own(account, "/reports/me?limit=100") if item["reason"] == reason), None
        )
        if existing:
            return existing
        created = client.checked(
            "POST", "/reports", {"type": kind, "target_id": target, "reason": reason}, token(account), 201
        )
        summary["reports"] += 1
        if outcome is not None:
            lease_report(created["id"])
            client.checked(
                "POST",
                "/moderation/reports/" + created["id"] + "/resolve",
                {"accepted": outcome, "reason": resolution},
                reviewer["access_token"],
            )
        return created

    if not any(item["reason"] == DUPLICATE_REASON for item in own("user", "/reports/me?limit=100")):
        status, duplicate = client.api("GET", "/nodes/ember-isle")
        if status == 404:
            parent = client.checked("GET", "/nodes/archipelago-isles")["id"]
            print("Showcase: duplicate article for deletion", file=sys.stderr)
            decide(
                submit(
                    "user",
                    {
                        "type": "new_article",
                        "slug": "ember-isle",
                        "parent_id": parent,
                        "language": "ru",
                        "title": "Остров Угля",
                        "markdown": "# Остров Угля\n\nВулканический остров в центре архипелага.\n",
                    },
                )
            )
            duplicate = client.checked("GET", "/nodes/ember-isle")
        report(
            "user",
            "node_deletion",
            duplicate["id"],
            DUPLICATE_REASON,
            True,
            "Статья удалена, ссылки ведут на «Остров Углей».",
        )

    def comments(path):
        items, after = [], None
        while True:
            batch = client.checked("GET", path + "?limit=100" + ("&after=" + after if after else ""))
            items += batch["items"]
            after = batch.get("next_cursor")
            if not after:
                return items

    def thread(translation_id, entries, parent=None):
        path = "/translations/" + translation_id + "/comments"
        existing = comments("/comments/" + parent + "/replies" if parent else path)
        created = {}
        for account, text, replies in entries:
            if text == SPAM and spam_handled:
                continue
            item = next(
                (
                    value
                    for value in existing
                    if value.get("text") == text or (value.get("text") or "").startswith(text + " (")
                ),
                None,
            )
            if item is None:
                body = {"text": text}
                if parent:
                    body["parent_id"] = parent
                item = client.checked("POST", path, body, token(account), 201)
                summary["comments"] += 1
            created[text] = item
            created.update(thread(translation_id, replies, item["id"]))
        return created

    spam_reason = "Реклама и спам в обсуждении."
    spam_handled = any(item["reason"] == spam_reason for item in own("tidewarden", "/reports/me?limit=100"))
    posted = {}
    for slug, language, entries in DISCUSSIONS:
        posted.update(thread(translation(slug, language)["translation_id"], entries))

    question = posted["Купол виден даже с Серой Стражи?"]
    if question.get("text") == "Купол виден даже с Серой Стражи?":
        client.checked(
            "PATCH",
            "/comments/" + question["id"],
            {"text": "Купол виден даже с Серой Стражи? (уточняю: в ясную ночь)"},
            token("user"),
        )

    spam = posted.get(SPAM)
    if spam:
        report("tidewarden", "comment", spam["id"], spam_reason, True, "Комментарий удалён как спам.")
        status, body = client.api("DELETE", "/comments/" + spam["id"], None, reviewer["access_token"])
        if status not in (200, 204):
            raise RuntimeError("Cannot delete demo spam comment: " + str(body))
    report(
        "chronicler",
        "article",
        translation("witcher-bestiary", "en")["node_id"],
        "The leshen section should mention that it can be bound to a village.",
        False,
        "Already covered by the totem paragraph; feel free to propose an expanded edit.",
    )
    report("bard", "comment", posted[RUDE]["id"], "Грубый тон по отношению к другим участникам.")

    kaer_ru = translation("kaer-morhen", "ru")
    if kaer_ru is None:
        proposal = submit(
            "bard",
            {
                "type": "new_translation",
                "node_id": kaer["id"],
                "language": "ru",
                "title": "Каэр Морхен",
                "markdown": render("kaer-morhen", "ru", 1, urls),
            },
        )
        summary["pending"] += bool(proposal.get("created"))
    if client.api("GET", "/nodes/whispering-reef")[0] == 404:
        markdown = render("whispering-reef", "ru", 1, urls)
        parent = client.checked("GET", "/nodes/archipelago-isles")["id"]
        proposal = submit(
            "tidewarden",
            {
                "type": "new_article",
                "slug": "whispering-reef",
                "parent_id": parent,
                "language": "ru",
                "title": "Шепчущий риф",
                "markdown": markdown,
            },
            missing_images(markdown),
        )
        summary["pending"] += bool(proposal.get("created"))
    isles = translation("archipelago-isles", "en")
    if PENDING_NOTE not in isles["markdown"]:
        proposal = submit(
            "cartographer",
            {
                "type": "text_change",
                "translation_id": isles["translation_id"],
                "base_version_id": isles["id"],
                "markdown": isles["markdown"] + "\n" + PENDING_NOTE + "\n",
            },
        )
        summary["pending"] += bool(proposal.get("created"))
    summary["article"] = "/wiki/ashen-archipelago/ru"
    return summary


def main():
    import seed

    seed.CONFIG = seed.load_config()
    seed.BASE_URL = os.environ.get("LORE_API_URL", "http://127.0.0.1:" + seed.CONFIG["GATEWAY_PORT"]).rstrip(
        "/"
    )
    users = seed.ensure_users()
    print(json.dumps(populate(seed, users), ensure_ascii=False))


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError) as error:
        print("Showcase seed failed: " + str(error), file=sys.stderr)
        sys.exit(1)
