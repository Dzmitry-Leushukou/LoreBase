import argparse
import json
import os
from pathlib import Path
import sys
import time
import urllib.error
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
CONFIG = {}
BASE_URL = ""


def load_config():
    path = ROOT / ".env"
    if not path.is_file():
        raise RuntimeError("Create .env from .env.example and configure it before seeding.")
    values = {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        values[key.strip()] = value.strip().strip("\"'")
    required = ("GATEWAY_PORT", "SUPERADMIN_LOGIN", "SUPERADMIN_PASSWORD", "DEMO_PASSWORD")
    for key in required:
        values[key] = os.environ.get(key, values.get(key, ""))
        if not values[key]:
            raise RuntimeError("Missing setting in .env: " + key)
    return values


def api(method, path, body=None, token=None, _rate_retry=True):
    headers = {"Content-Type": "application/json"}
    if token:
        headers["Authorization"] = "Bearer " + token
    data = None if body is None else json.dumps(body).encode()
    request = urllib.request.Request(BASE_URL + path, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(request, timeout=30) as response:
            raw = response.read()
            return response.status, json.loads(raw) if raw else None
    except urllib.error.HTTPError as error:
        data = error.read()
        status = error.code
        error.close()
        try:
            result = json.loads(data)
        except ValueError:
            result = {"error": data.decode(errors="replace")[:200]}
        if (
            status == 429
            and isinstance(result, dict)
            and result.get("error") == "rate_limit_exceeded"
            and _rate_retry
        ):
            delay = min(60, max(1, int(error.headers.get("Retry-After", "60"))))
            print("API request limit reached; continuing in " + str(delay) + " seconds...", file=sys.stderr)
            time.sleep(delay)
            return api(method, path, body, token, _rate_retry=False)
        return status, result
    except urllib.error.URLError as error:
        raise RuntimeError(
            "API unavailable at " + BASE_URL + ". Start the project with docker compose up -d --build --wait."
        ) from error


def checked(method, path, body=None, token=None, expected=200):
    status, result = api(method, path, body, token)
    if status != expected:
        raise RuntimeError(method + " " + path + ": " + str(status) + " " + str(result))
    return result


def sign_in(name, password):
    return checked("POST", "/auth/login", {"login": name, "password": password})


DEMO_LOGINS = {
    "admin": "elena_voss",
    "moderator": "mark_holloway",
    "user": "anna_lebedeva",
    "banned": "gold_seller_77",
    "cartographer": "nina_brandt",
    "chronicler": "pavel_orlov",
    "bard": "liam_reyes",
    "tidewarden": "sofia_marin",
    "translator": "james_whitlock",
    "storyteller": "darya_volkova",
    "folklorist": "irina_belova",
    "illustrator": "tom_ashford",
}
LEGACY_LOGINS = {"user": "demo_reader"}


def legacy_login(key):
    return LEGACY_LOGINS.get(key, "demo_" + key)


def find_user(login, owner):
    found = checked("GET", "/users?limit=5&q=" + login, None, owner["access_token"])["items"]
    return next((item for item in found if item["login"].lower() == login.lower()), None)


def demo_account(key, owner):
    login = DEMO_LOGINS[key]
    password = CONFIG["DEMO_PASSWORD"]
    status, session = api("POST", "/auth/login", {"login": login, "password": password})
    if status in (200, 403):
        return status, session
    old = legacy_login(key)
    legacy = find_user(old, owner)
    if legacy:
        if legacy["banned"]:
            checked("DELETE", "/users/" + legacy["id"] + "/ban", None, owner["access_token"])
        previous = sign_in(old, password)
        checked("PATCH", "/users/me", {"login": login}, previous["access_token"])
        if legacy["banned"]:
            checked("POST", "/users/" + legacy["id"] + "/ban", {}, owner["access_token"])
    else:
        checked("POST", "/auth/register", {"login": login, "password": password}, expected=201)
    return api("POST", "/auth/login", {"login": login, "password": password})


def account(key, owner, role="user"):
    status, session = demo_account(key, owner)
    if status != 200:
        raise RuntimeError("Cannot sign in demo account " + DEMO_LOGINS[key] + ": " + str(session))
    if session["user"]["role"] != role:
        checked("PUT", "/users/" + session["user"]["id"] + "/role", {"role": role}, owner["access_token"])
        session = sign_in(DEMO_LOGINS[key], CONFIG["DEMO_PASSWORD"])
    return session


def ensure_users():
    owner = sign_in(CONFIG["SUPERADMIN_LOGIN"], CONFIG["SUPERADMIN_PASSWORD"])
    users = {"superadmin": owner}
    for role in ("admin", "moderator", "user"):
        users[role] = account(role, owner, role)
    status, session = demo_account("banned", owner)
    if status == 200:
        checked("POST", "/users/" + session["user"]["id"] + "/ban", {}, owner["access_token"])
    elif status != 403 or session.get("error") != "user_banned":
        raise RuntimeError("Cannot prepare banned demo account: " + str(session))
    return users


def take_for_review(proposal_id, moderator_token):
    current = checked("GET", "/proposals/" + proposal_id, token=moderator_token)
    reviewer = checked("GET", "/users/me", token=moderator_token)["id"]
    if current.get("moderator_id") == reviewer and current.get("lease_until"):
        return
    skipped = set()
    while True:
        status, leased = api("POST", "/moderation/proposals/next", {}, moderator_token)
        if status == 204:
            raise RuntimeError(
                "Demo proposal " + proposal_id + " is reserved by another moderator. Rerun the seed later."
            )
        if status != 200:
            raise RuntimeError("Cannot take the next moderation item: " + str(leased))
        if leased["id"] == proposal_id:
            return
        if leased["id"] in skipped:
            raise RuntimeError("Review proposal " + leased["id"] + " and rerun the seed.")
        skipped.add(leased["id"])


def submit_and_approve(payload, author_token, moderator_token):
    proposal = checked("POST", "/proposals", payload, author_token, expected=201)
    take_for_review(proposal["id"], moderator_token)
    resolved = checked("POST", "/moderation/proposals/" + proposal["id"] + "/approve", {}, moderator_token)
    if resolved["status"] != "approved":
        raise RuntimeError("Demo proposal was not approved: " + str(resolved))
    return resolved


ARTICLES = [
    (
        "the-witcher",
        None,
        "The Witcher",
        "Ведьмак",
        "The world of the books by Andrzej Sapkowski and the games by CD Projekt Red. Start with [[witcher-characters]].",
        "Мир книг Анджея Сапковского и игр CD Projekt Red. Начните с [[witcher-characters]].",
    ),
    (
        "witcher-characters",
        "the-witcher",
        "Characters",
        "Персонажи",
        "Witchers, sorceresses and kings of the Continent. Start with [[geralt-of-rivia]].",
        "Ведьмаки, чародейки и короли Континента. Начните с [[geralt-of-rivia]].",
    ),
    (
        "geralt-of-rivia",
        "witcher-characters",
        "Geralt of Rivia",
        "Геральт из Ривии",
        "Geralt is a witcher trained at Kaer Morhen. His silver sword faces monsters, while his choices shape the lives of people.",
        "Геральт — ведьмак из школы Волка. Серебряный меч помогает ему сражаться с чудовищами.",
    ),
    (
        "kaer-morhen",
        "geralt-of-rivia",
        "Kaer Morhen",
        None,
        "The mountain fortress is a winter refuge and training ground for witchers.",
        None,
    ),
    (
        "heroes-of-might-and-magic",
        None,
        "Heroes of Might and Magic",
        "Герои Меча и Магии",
        "Articles about the Heroes of Might and Magic series: towns, creatures and heroes. See [[heroes-factions]].",
        "Статьи о серии Heroes of Might and Magic: города, существа и герои. См. [[heroes-factions]].",
    ),
    (
        "heroes-factions",
        "heroes-of-might-and-magic",
        "Factions",
        "Фракции",
        "Each faction has its own town, creatures and heroes. The forest faction is the [[rampart]].",
        "У каждой фракции свой город, существа и герои. Лесная фракция — [[rampart]].",
    ),
    (
        "rampart",
        "heroes-factions",
        "Rampart",
        "Оплот",
        "Rampart is the forest town of Heroes of Might and Magic III: elves, dendroids, unicorns and green dragons.",
        "Оплот — лесной город из Heroes of Might and Magic III: эльфы, дендроиды, единороги и зелёные драконы.",
    ),
    (
        "green-dragons",
        "rampart",
        "Green Dragons",
        "Зелёные драконы",
        "Green dragons are the level 7 creatures of the Rampart. Their breath hits the target and the creature right behind it.",
        "Зелёные драконы — существа седьмого уровня Оплота. Их дыхание бьёт по цели и по существу прямо за ней.",
    ),
]


WITCHER_SLUGS = {"the-witcher", "witcher-characters", "geralt-of-rivia", "kaer-morhen"}


def article_author(users, slug):
    key = "tidewarden" if slug in WITCHER_SLUGS else "storyteller"
    if key not in users:
        users[key] = account(key, users["superadmin"])
    return users[key]["access_token"]


def seed_articles(users):
    created = 0
    for slug, parent, title, russian_title, text, russian_text in ARTICLES:
        for language, heading, markdown in [("en", title, text), ("ru", russian_title, russian_text)]:
            if heading is None:
                continue
            status, existing = api("GET", "/nodes/" + slug + "/translations/" + language)
            if status == 200:
                continue
            if status != 404:
                raise RuntimeError("Cannot inspect demo article: " + str(existing))
            node_status, node = api("GET", "/nodes/" + slug)
            if node_status not in (200, 404):
                raise RuntimeError("Cannot inspect demo node: " + str(node))
            payload = {
                "language": language,
                "title": heading,
                "markdown": "# " + heading + "\n\n" + markdown + "\n",
            }
            if node_status == 200:
                payload.update({"type": "new_translation", "node_id": node["id"]})
            else:
                payload.update({"type": "new_article" if parent else "new_root", "slug": slug})
                if parent:
                    payload["parent_id"] = checked("GET", "/nodes/" + parent)["id"]
            submit_and_approve(payload, article_author(users, slug), users["moderator"]["access_token"])
            seed_history(
                users, slug, language, checked("GET", "/nodes/" + slug + "/translations/" + language)
            )
            created += 1
    return created


def seed_history(users, slug, language, current):
    if slug not in ("geralt-of-rivia", "rampart"):
        return
    heading, note = {
        ("geralt-of-rivia", "en"): ("Horse", "Geralt calls every horse he owns Roach."),
        ("geralt-of-rivia", "ru"): ("Лошадь", "Всех своих лошадей Геральт зовёт Плотвой."),
        ("rampart", "en"): (
            "First appearance",
            "Rampart first appeared in Heroes of Might and Magic III in 1999.",
        ),
        ("rampart", "ru"): (
            "Первое появление",
            "Оплот впервые появился в Heroes of Might and Magic III в 1999 году.",
        ),
    }[(slug, language)]
    if "## " + heading in current["markdown"]:
        return
    update = {
        "type": "text_change",
        "translation_id": current["translation_id"],
        "base_version_id": current["id"],
        "markdown": current["markdown"] + "\n## " + heading + "\n\n" + note + "\n",
    }
    submit_and_approve(update, article_author(users, slug), users["moderator"]["access_token"])


def own_items(path, token):
    while True:
        batch = checked("GET", path, token=token)
        yield from batch["items"]
        if not batch.get("next_cursor"):
            return
        path = path.split("&before=", 1)[0] + "&before=" + batch["next_cursor"]


def seed_pending(users):
    marker = "His medallion vibrates when magic is near."
    own = own_items("/users/me/edits?limit=100", users["user"]["access_token"])
    for item in own:
        if item["status"] == "pending" and marker in (item.get("new_text") or ""):
            return item["id"]
    current = checked("GET", "/nodes/geralt-of-rivia/translations/en")
    proposal = checked(
        "POST",
        "/proposals",
        {
            "type": "text_change",
            "translation_id": current["translation_id"],
            "base_version_id": current["id"],
            "markdown": current["markdown"] + "\n" + marker + "\n",
        },
        users["user"]["access_token"],
        expected=201,
    )
    return proposal["id"]


def seed_discussion(users, pending_reports):
    token = users["user"]["access_token"]
    reviewer = users["moderator"]["access_token"]
    article = checked("GET", "/nodes/geralt-of-rivia/translations/en")
    path = "/translations/" + article["translation_id"] + "/comments"
    top = checked("GET", path + "?limit=100")["items"]
    parent = next(
        (
            item
            for item in top
            if item.get("text") == "Which Geralt story would you recommend to a new reader?"
        ),
        None,
    )
    if not parent:
        parent = checked(
            "POST", path, {"text": "Which Geralt story would you recommend to a new reader?"}, token, 201
        )
    for text, account in [
        ("The Last Wish is a wonderful place to start.", "moderator"),
        ("Agreed. It introduces the world one story at a time.", "user"),
    ]:
        replies = checked("GET", "/comments/" + parent["id"] + "/replies?limit=100")["items"]
        child = next((item for item in replies if item.get("text") == text), None)
        if not child:
            child = checked(
                "POST", path, {"text": text, "parent_id": parent["id"]}, users[account]["access_token"], 201
            )
        parent = child
    first = next(
        item
        for item in checked("GET", path + "?limit=100")["items"]
        if item.get("text") == "Which Geralt story would you recommend to a new reader?"
    )
    direct = checked("GET", "/comments/" + first["id"] + "/replies?limit=100")["items"]
    for text in [
        "The Sword of Destiny is a great second collection.",
        "The games are a good companion to the books.",
        "Read the short stories before starting the saga.",
        "The audiobooks are another welcoming introduction.",
    ]:
        if not any(item.get("text") == text for item in direct):
            checked("POST", path, {"text": text, "parent_id": first["id"]}, token, 201)
    for index in range(6):
        text = "Field note " + str(index + 1) + ": the books add more context to the games."
        if not any(item.get("text") == text for item in top):
            checked("POST", path, {"text": text}, token, 201)
    seed_russian_discussion(users)
    reports = own_items("/reports/me?limit=100", token)
    reason = (
        "Please review this source citation."
        if pending_reports
        else "Please verify the chronology against the short stories."
    )
    report = next(
        (
            item
            for item in reports
            if item["reason"] == reason and (not pending_reports or item["status"] in ("new", "in_progress"))
        ),
        None,
    )
    if not report:
        report = checked(
            "POST",
            "/reports",
            {"type": "article", "target_id": article["node_id"], "reason": reason},
            token,
            201,
        )
        if not pending_reports:
            leased = checked("POST", "/moderation/reports/next", {}, reviewer)
            if not leased or leased["id"] != report["id"]:
                raise RuntimeError("Unexpected report ahead of demo seed")
            checked(
                "POST",
                "/moderation/reports/" + report["id"] + "/resolve",
                {"accepted": False, "reason": "The chronology has been verified."},
                reviewer,
            )
    return report["id"]


def seed_russian_discussion(users):
    article = checked("GET", "/nodes/geralt-of-rivia/translations/ru")
    path = "/translations/" + article["translation_id"] + "/comments"
    text = "С какой книги лучше начать знакомство с Геральтом?"
    top = checked("GET", path + "?limit=100")["items"]
    parent = next((item for item in top if item.get("text") == text), None)
    if not parent:
        parent = checked("POST", path, {"text": text}, users["user"]["access_token"], 201)
    replies = checked("GET", "/comments/" + parent["id"] + "/replies?limit=100")["items"]
    for text, account in [
        ("Советую «Последнее желание»: рассказы постепенно знакомят с миром.", "moderator"),
        ("Добавлю ссылки на рассказы в следующей правке статьи.", "user"),
    ]:
        if not any(item.get("text") == text for item in replies):
            checked(
                "POST", path, {"text": text, "parent_id": parent["id"]}, users[account]["access_token"], 201
            )


def main():
    global CONFIG, BASE_URL
    parser = argparse.ArgumentParser(
        description="Prepare LoreBase demo accounts, articles, discussions and moderation items through the API."
    )
    parser.add_argument("--users-only", action="store_true", help="Prepare demo accounts only.")
    parser.add_argument(
        "--published-only",
        action="store_true",
        help="Do not create pending demo proposals or reports (used by API tests).",
    )
    parser.add_argument(
        "--heroes5", action="store_true", help="Also publish the bundled Heroes V articles and illustrations."
    )
    parser.add_argument(
        "--showcase",
        action="store_true",
        help="Also publish the extended demo: more articles, versions, images, avatars, discussions, reports and pending items.",
    )
    parser.add_argument(
        "--folklore",
        action="store_true",
        help="Also publish the bilingual Slavic Folk Tales section illustrated with public-domain paintings.",
    )
    options = parser.parse_args()
    CONFIG = load_config()
    BASE_URL = os.environ.get("LORE_API_URL", "http://127.0.0.1:" + CONFIG["GATEWAY_PORT"]).rstrip("/")
    for service in (
        "user-service",
        "article-service",
        "comment-service",
        "report-service",
        "notification-service",
    ):
        checked("GET", "/services/" + service + "/health")
    users = ensure_users()
    count = 0 if options.users_only else seed_articles(users)
    heroes = None
    if options.heroes5 and not options.users_only:
        import seed_heroes5

        heroes = seed_heroes5.populate(sys.modules[__name__], users)
    folklore = None
    if options.folklore and not options.users_only:
        import seed_folklore

        folklore = seed_folklore.populate(sys.modules[__name__], users)
    showcase = None
    if options.showcase and not options.users_only:
        import seed_showcase

        showcase = seed_showcase.populate(sys.modules[__name__], users)
    report = None if options.users_only else seed_discussion(users, not options.published_only)
    pending = None if options.users_only or options.published_only else seed_pending(users)
    print(
        json.dumps(
            {
                "pending_proposal": pending,
                "demo_report": report,
                "heroes5": heroes,
                "showcase": showcase,
                "folklore": folklore,
                "users": {role: session["user"]["login"] for role, session in users.items()},
                "created_translations": count,
            },
            ensure_ascii=False,
        )
    )


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError) as error:
        print("Demo seed failed: " + str(error), file=sys.stderr)
        sys.exit(1)
