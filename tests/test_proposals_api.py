import base64
from concurrent.futures import ThreadPoolExecutor
import json
import subprocess
import time
import unittest
import urllib.error
import urllib.request
import uuid
from api_support import CONFIG, login, register, request, root_login
from proposal_support import checked, decide, lease, propose, root_proposal

PNG = base64.b64decode(
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+aH1kAAAAASUVORK5CYII="
)


def sql(statement):
    result = subprocess.run(
        [
            "docker",
            "compose",
            "exec",
            "-T",
            "postgres",
            "psql",
            "-U",
            "postgres",
            "-d",
            "article_service",
            "-v",
            "ON_ERROR_STOP=1",
            "-Atc",
            statement,
        ],
        capture_output=True,
        text=True,
        check=True,
    )
    return result.stdout.strip()


class ProposalApiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.admin = root_login()
        cls.moderators = []
        for index in range(2):
            account = register("reviewer")
            checked(
                "PUT", "/users/" + account["id"] + "/role", {"role": "moderator"}, cls.admin["access_token"]
            )
            cls.moderators.append(login(account["login"]))

    def setUp(self):
        account = register("editor")
        self.author = login(account["login"])
        self.token = self.author["access_token"]
        self.moderator = self.moderators[0]

    def assert_status(self, expected, response):
        status, body = response
        self.assertEqual(expected, status, str(body) if status != expected else "")
        return body

    def base(self):
        proposal = root_proposal(self.token)
        decide(proposal, self.moderator)
        return checked("GET", "/nodes/" + proposal["slug"] + "/translations/en")

    def change(self, current, **changes):
        body = {
            "type": "text_change",
            "translation_id": current["translation_id"],
            "base_version_id": current["id"],
            "markdown": current["markdown"] + "A revised chapter\n",
        }
        body.update(changes)
        return checked("POST", "/proposals", body, self.token, expected=201)

    def test_creation_privacy_translations_and_slug_reservation(self):
        proposal = root_proposal(self.token)
        self.assertEqual("pending", proposal["status"])
        self.assert_status(404, request("GET", "/nodes/" + proposal["slug"]))
        outsider = login(register("outsider")["login"])
        self.assert_status(
            403, request("GET", "/proposals/" + proposal["id"], token=outsider["access_token"])
        )
        self.assert_status(
            200, request("GET", "/proposals/" + proposal["id"], token=self.moderator["access_token"])
        )
        self.assert_status(
            409,
            request(
                "POST", "/moderation/proposals/" + proposal["id"] + "/approve", {}, self.admin["access_token"]
            ),
        )
        body = {
            "type": "new_root",
            "slug": proposal["slug"],
            "title": "Collision",
            "language": "en",
            "markdown": "collision",
        }
        self.assert_status(409, request("POST", "/proposals", body, self.token))
        self.assertEqual("approved", decide(proposal, self.moderator)["status"])
        published = checked("GET", "/nodes/" + proposal["slug"] + "/translations/en")
        self.assertEqual("Original research\n", published["markdown"])
        self.assert_status(409, request("POST", "/proposals", body, self.token))
        russian = propose(
            self.token,
            type="new_translation",
            node_id=published["node_id"],
            language="ru",
            title="Исследование",
            markdown="Новая статья\n",
        )
        decide(russian, self.moderator)
        self.assertEqual(
            "Исследование", checked("GET", "/nodes/" + proposal["slug"] + "/translations/ru")["title"]
        )
        own = checked("GET", "/users/me/edits", token=self.token)["items"]
        self.assertEqual({proposal["id"], russian["id"]}, {item["id"] for item in own})

    def test_outdated_siblings_and_stale_base(self):
        current = self.base()
        first = self.change(current)
        sibling = self.change(current, markdown="A competing chapter\n")
        self.assertEqual("approved", decide(first, self.moderator)["status"])
        self.assertEqual(
            "outdated", checked("GET", "/proposals/" + sibling["id"], token=self.token)["status"]
        )
        stale = self.change(current, markdown="This base is no longer current\n")
        self.assertEqual("outdated", decide(stale, self.moderator)["status"])
        public = checked("GET", "/nodes/" + current["slug"] + "/translations/en")
        self.assertEqual(first["new_text"], public["markdown"])
        items = checked("GET", "/audit?limit=100", token=self.admin["access_token"])["items"]
        deadline = time.monotonic() + 8
        while not {sibling["id"], stale["id"]} <= {
            item["target"] for item in items if item["action"] == "article.edit.outdated"
        }:
            self.assertLess(time.monotonic(), deadline, "Outdated events did not reach the audit log")
            time.sleep(0.1)
            items = checked("GET", "/audit?limit=100", token=self.admin["access_token"])["items"]

    def test_queue_exclusivity_expiry_and_self_review(self):
        proposals = [root_proposal(self.token) for _ in range(2)]
        with ThreadPoolExecutor(max_workers=2) as pool:
            leased = list(
                pool.map(
                    lambda moderator: checked(
                        "POST", "/moderation/proposals/next", {}, moderator["access_token"]
                    ),
                    self.moderators,
                )
            )
        self.assertEqual({item["id"] for item in proposals}, {item["id"] for item in leased})
        self.assertNotEqual(leased[0]["id"], leased[1]["id"])
        again = checked("POST", "/moderation/proposals/next", {}, self.moderators[0]["access_token"])
        self.assertEqual(leased[0]["id"], again["id"])
        self.assert_status(
            409,
            request(
                "POST",
                "/moderation/proposals/" + leased[0]["id"] + "/approve",
                {},
                self.moderators[1]["access_token"],
            ),
        )
        sql(
            "UPDATE edit_proposals SET lease_until=now()-interval '1 second' WHERE id='"
            + leased[0]["id"]
            + "'"
        )
        self.assert_status(
            409,
            request(
                "POST",
                "/moderation/proposals/" + leased[0]["id"] + "/approve",
                {},
                self.moderators[0]["access_token"],
            ),
        )
        checked(
            "POST",
            "/moderation/proposals/" + leased[1]["id"] + "/reject",
            {},
            self.moderators[1]["access_token"],
        )
        reissued = checked("POST", "/moderation/proposals/next", {}, self.moderators[1]["access_token"])
        self.assertEqual(leased[0]["id"], reissued["id"])
        checked(
            "POST",
            "/moderation/proposals/" + reissued["id"] + "/reject",
            {},
            self.moderators[1]["access_token"],
        )
        own = root_proposal(self.moderator["access_token"])
        self.assert_status(
            204, request("POST", "/moderation/proposals/next", {}, self.moderator["access_token"])
        )
        decide(own, self.admin)
        self_proposal = root_proposal(self.admin["access_token"])
        decide(self_proposal, self.admin)
        deadline = time.monotonic() + 8
        while True:
            items = checked("GET", "/audit?limit=100", token=self.admin["access_token"])["items"]
            approvals = [
                item
                for item in items
                if item["target"] == self_proposal["id"] and item["action"] == "article.edit.approved"
            ]
            if approvals:
                self.assertTrue(approvals[0]["data"]["self_approval"])
                break
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.1)

    def test_image_publication_background_and_rejection(self):
        image_id = str(uuid.uuid4())
        public_url = (
            "http://localhost:" + CONFIG["MINIO_PORT"] + "/article-service/public/images/" + image_id + ".png"
        )
        proposal = propose(
            self.token,
            type="new_root",
            slug="image-" + uuid.uuid4().hex,
            title="Illustrated universe",
            language="en",
            markdown="![Landscape](" + public_url + ")\n",
        )
        upload = checked(
            "POST",
            "/proposals/" + proposal["id"] + "/images",
            {"id": image_id, "size": len(PNG), "format": "png", "background": True},
            self.token,
        )
        self.assertEqual(public_url, upload["public_url"])
        retry = checked(
            "POST",
            "/proposals/" + proposal["id"] + "/images",
            {"id": image_id, "size": len(PNG), "format": "png", "background": True},
            self.token,
        )
        self.assertEqual(upload["id"], retry["id"])
        self.assert_status(
            409,
            request(
                "POST",
                "/proposals/" + proposal["id"] + "/images",
                {"id": image_id, "size": len(PNG) + 1, "format": "png"},
                self.token,
            ),
        )
        self.assertEqual(1, len(checked("GET", "/proposals/" + proposal["id"], token=self.token)["images"]))
        with self.assertRaises(urllib.error.HTTPError) as private:
            urllib.request.urlopen(upload["public_url"], timeout=10)
        self.assertIn(private.exception.code, (403, 404))
        private.exception.close()
        with urllib.request.urlopen(
            urllib.request.Request(
                upload["url"], data=PNG, headers={"Content-Type": "image/png"}, method="PUT"
            ),
            timeout=20,
        ) as response:
            self.assertEqual(200, response.status)
        pending = checked("GET", "/proposals/" + proposal["id"], token=self.moderator["access_token"])
        with urllib.request.urlopen(pending["images"][0]["url"], timeout=10) as response:
            self.assertEqual(PNG, response.read())
        decide(proposal, self.moderator)
        with urllib.request.urlopen(public_url, timeout=10) as response:
            self.assertEqual(PNG, response.read())
        node = checked("GET", "/nodes/" + proposal["slug"])
        self.assertEqual(public_url, node["background_url"])
        current = checked("GET", "/nodes/" + proposal["slug"] + "/translations/en")
        background = propose(
            self.token,
            type="text_change",
            translation_id=current["translation_id"],
            base_version_id=current["id"],
            background_changed=True,
        )
        decide(background, self.moderator)
        after = checked("GET", "/nodes/" + proposal["slug"] + "/translations/en")
        self.assertEqual(current["markdown"], after["markdown"])
        self.assertIsNone(after["background_url"])
        rejected = root_proposal(self.token)
        upload = checked(
            "POST",
            "/proposals/" + rejected["id"] + "/images",
            {"size": len(PNG), "format": "png"},
            self.token,
        )
        with urllib.request.urlopen(
            urllib.request.Request(
                upload["url"], data=PNG, headers={"Content-Type": "image/png"}, method="PUT"
            ),
            timeout=20,
        ):
            pass
        decide(rejected, self.moderator, approve=False)
        with self.assertRaises(urllib.error.HTTPError) as removed:
            urllib.request.urlopen(upload["preview_url"], timeout=10)
        self.assertEqual(404, removed.exception.code)
        removed.exception.close()

    def test_invalid_image_content_and_size_limits(self):
        proposal = root_proposal(self.token)
        self.assert_status(
            400,
            request(
                "POST",
                "/proposals/" + proposal["id"] + "/images",
                {"size": 20971521, "format": "png"},
                self.token,
            ),
        )
        self.assert_status(
            400,
            request(
                "POST", "/proposals/" + proposal["id"] + "/images", {"size": 10, "format": "gif"}, self.token
            ),
        )
        upload = checked(
            "POST", "/proposals/" + proposal["id"] + "/images", {"size": 8, "format": "png"}, self.token
        )
        oversized = urllib.request.Request(
            upload["url"], data=b"invalidxx", headers={"Content-Type": "image/png"}, method="PUT"
        )
        with self.assertRaises(urllib.error.HTTPError) as failure:
            urllib.request.urlopen(oversized, timeout=10)
        self.assertEqual(403, failure.exception.code)
        failure.exception.close()
        with urllib.request.urlopen(
            urllib.request.Request(
                upload["url"], data=b"invalidx", headers={"Content-Type": "image/png"}, method="PUT"
            ),
            timeout=10,
        ):
            pass
        lease(proposal, self.moderator)
        self.assert_status(
            422,
            request(
                "POST",
                "/moderation/proposals/" + proposal["id"] + "/approve",
                {},
                self.moderator["access_token"],
            ),
        )
        self.assert_status(404, request("GET", "/nodes/" + proposal["slug"]))
        decide(proposal, self.moderator, approve=False)
        count = root_proposal(self.token)
        for _ in range(20):
            checked("POST", "/proposals/" + count["id"] + "/images", {"size": 1, "format": "png"}, self.token)
        self.assert_status(
            400,
            request(
                "POST", "/proposals/" + count["id"] + "/images", {"size": 1, "format": "png"}, self.token
            ),
        )
        decide(count, self.moderator, approve=False)
        total = root_proposal(self.token)
        for _ in range(5):
            checked(
                "POST",
                "/proposals/" + total["id"] + "/images",
                {"size": 20971520, "format": "png"},
                self.token,
            )
        self.assert_status(
            400,
            request(
                "POST", "/proposals/" + total["id"] + "/images", {"size": 1, "format": "png"}, self.token
            ),
        )
        decide(total, self.moderator, approve=False)
        count_limited = root_proposal(self.token)
        for _ in range(20):
            checked(
                "POST",
                "/proposals/" + count_limited["id"] + "/images",
                {"size": 1, "format": "png"},
                self.token,
            )
        self.assert_status(
            400,
            request(
                "POST",
                "/proposals/" + count_limited["id"] + "/images",
                {"size": 1, "format": "png"},
                self.token,
            ),
        )
        decide(count_limited, self.moderator, approve=False)

    def test_pending_and_daily_anti_spam(self):
        proposals = [root_proposal(self.token) for _ in range(5)]
        self.assert_status(
            429,
            request(
                "POST",
                "/proposals",
                {
                    "type": "new_root",
                    "slug": "spam-" + uuid.uuid4().hex,
                    "title": "Limit",
                    "language": "en",
                    "markdown": "limit",
                },
                self.token,
            ),
        )
        for proposal in proposals:
            decide(proposal, self.moderator, approve=False)
        for _ in range(15):
            decide(root_proposal(self.token), self.moderator, approve=False)
        status, result = request(
            "POST",
            "/proposals",
            {
                "type": "new_root",
                "slug": "daily-" + uuid.uuid4().hex,
                "title": "Limit",
                "language": "en",
                "markdown": "limit",
            },
            self.token,
        )
        self.assertEqual(429, status)
        self.assertEqual("daily_proposal_limit", result["error"])

    def test_move_with_subtree_and_immutable_slug(self):
        current = self.base()
        child = propose(
            self.token,
            type="new_article",
            parent_id=current["node_id"],
            slug="child-" + uuid.uuid4().hex,
            title="Child",
            language="en",
            markdown="Child article\n",
        )
        decide(child, self.moderator)
        node = checked("GET", "/nodes/" + child["slug"])
        self.assert_status(
            409,
            request(
                "POST",
                "/proposals",
                {"type": "move", "node_id": current["node_id"], "parent_id": node["id"]},
                self.token,
            ),
        )
        other = root_proposal(self.token)
        decide(other, self.moderator)
        other_node = checked("GET", "/nodes/" + other["slug"])
        move = propose(self.token, type="move", node_id=current["node_id"], parent_id=other_node["id"])
        decide(move, self.moderator)
        moved = checked("GET", "/nodes/" + child["slug"])
        self.assertEqual(
            [other["slug"], current["slug"], child["slug"]], [item["slug"] for item in moved["breadcrumbs"]]
        )
        self.assertEqual(current["slug"], checked("GET", "/nodes/" + current["slug"])["slug"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
