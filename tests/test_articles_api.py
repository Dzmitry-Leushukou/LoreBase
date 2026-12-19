import json
from pathlib import Path
import subprocess
import sys
import unittest
import uuid
from urllib.parse import quote
from api_support import request, register, login, root_login
from proposal_support import propose, decide


class ArticleApiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        result = subprocess.run(
            [sys.executable, "scripts/seed.py", "--published-only"],
            capture_output=True,
            text=True,
            encoding="utf-8",
            timeout=90,
        )
        if result.returncode:
            raise AssertionError("Demo seeding failed: " + result.stderr[-1500:])

    def check(self, expected, response):
        status, body = response
        self.assertEqual(expected, status, str(body) if status != expected else "")
        return body

    def test_tree_languages_and_seed_idempotence(self):
        roots = self.check(200, request("GET", "/nodes"))["items"]
        self.assertTrue({"the-witcher", "heroes-of-might-and-magic"} <= {item["slug"] for item in roots})
        leaf = self.check(200, request("GET", "/nodes/kaer-morhen"))
        self.assertEqual(
            ["the-witcher", "witcher-characters", "geralt-of-rivia", "kaer-morhen"],
            [item["slug"] for item in leaf["breadcrumbs"]],
        )
        children = self.check(200, request("GET", "/nodes/witcher-characters/children"))["items"]
        self.assertEqual(["geralt-of-rivia"], [item["slug"] for item in children])
        missing = self.check(404, request("GET", "/nodes/kaer-morhen/translations/ru"))
        self.assertEqual("translation_not_available", missing["error"])
        self.assertEqual(["en"], missing["available_languages"])
        russian = self.check(200, request("GET", "/nodes/geralt-of-rivia/translations/ru"))
        self.assertEqual("Геральт из Ривии", russian["title"])
        before = self.check(200, request("GET", "/nodes/geralt-of-rivia/translations/en/history"))
        result = subprocess.run(
            [sys.executable, "scripts/seed.py", "--published-only"],
            capture_output=True,
            text=True,
            encoding="utf-8",
            timeout=90,
        )
        self.assertEqual(0, result.returncode, result.stderr[-1000:])
        self.assertEqual(0, json.loads(result.stdout)["created_translations"])
        after = self.check(200, request("GET", "/nodes/geralt-of-rivia/translations/en/history"))
        self.assertEqual(before, after)

    def test_history_diff_and_search_scope(self):
        author = login(register("history")["login"])
        reviewer = root_login()
        slug = "history-" + uuid.uuid4().hex
        original = propose(
            author["access_token"],
            type="new_root",
            slug=slug,
            title="History verification",
            language="en",
            markdown="Original chronicle\n",
        )
        decide(original, reviewer)
        current = self.check(200, request("GET", "/nodes/" + slug + "/translations/en"))
        change = propose(
            author["access_token"],
            type="text_change",
            translation_id=current["translation_id"],
            base_version_id=current["id"],
            markdown="Original chronicle\n\n## Field notes\nA verified addition\n",
        )
        decide(change, reviewer)
        history = self.check(200, request("GET", "/nodes/" + slug + "/translations/en/history?limit=1"))
        self.assertEqual(1, len(history["items"]))
        cursor = history["next_cursor"]
        self.assertIsNotNone(cursor)
        older = self.check(
            200, request("GET", "/nodes/" + slug + "/translations/en/history?limit=1&before=" + cursor)
        )
        self.assertEqual(1, len(older["items"]))
        self.assertNotEqual(cursor, older["items"][0]["id"])
        diff = self.check(200, request("GET", "/diff?from=" + older["items"][0]["id"] + "&to=" + cursor))
        self.assertTrue(
            any(line["operation"] == "insert" and "Field notes" in line["text"] for line in diff["lines"])
        )
        all_results = self.check(200, request("GET", "/search?q=dragon&lang=en"))["items"]
        self.assertTrue(any(item["slug"] == "green-dragons" for item in all_results))
        self.assertTrue(any("«HL»" in item["excerpt"] for item in all_results))
        scoped = self.check(200, request("GET", "/search?q=dragon&lang=en&branch=the-witcher"))["items"]
        self.assertEqual([], scoped)
        russian = self.check(200, request("GET", "/search?lang=ru&q=" + quote("дракон")))["items"]
        self.assertTrue(any(item["slug"] == "rampart" for item in russian))
        every = self.check(200, request("GET", "/search?q=" + quote("dragon OR дракон")))["items"]
        self.assertTrue({"en", "ru"} <= {item["language"] for item in every})
        self.check(400, request("GET", "/diff?from=invalid&to=invalid"))

    def test_sanitized_markdown_and_current_version_search(self):
        account = register("content")
        slug = "test-" + uuid.uuid4().hex

        def seed(markdown):
            status, current = request("GET", "/nodes/" + slug + "/translations/en")
            if status == 200:
                payload = {
                    "type": "text_change",
                    "translation_id": current["translation_id"],
                    "base_version_id": current["id"],
                    "markdown": markdown,
                }
            else:
                parent = self.check(200, request("GET", "/nodes/the-witcher"))
                payload = {
                    "type": "new_article",
                    "slug": slug,
                    "parent_id": parent["id"],
                    "language": "en",
                    "title": "Research archive",
                    "markdown": markdown,
                }
            proposal = propose(login(account["login"])["access_token"], **payload)
            decide(proposal, root_login())
            return self.check(200, request("GET", "/nodes/" + slug + "/translations/en"))

        first = seed("archivedquartz\n<script>alert(1)</script>\n[[the-witcher]]\n")
        self.assertNotIn("<script>", first["markdown"])
        self.assertIn("[[the-witcher]]", first["markdown"])
        second = seed("freshcobalt\n<img src=x onerror=alert(1)>\n")
        self.assertNotEqual(first["id"], second["id"])
        self.assertNotIn("<img", second["markdown"])
        old = self.check(200, request("GET", "/search?q=archivedquartz&branch=" + slug))["items"]
        self.assertEqual([], old)
        current = self.check(200, request("GET", "/search?q=freshcobalt&branch=" + slug))["items"]
        self.assertEqual([slug], [item["slug"] for item in current])
        self.check(404, request("POST", "/internal/seed", {}))


if __name__ == "__main__":
    unittest.main(verbosity=2)
