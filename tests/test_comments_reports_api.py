from concurrent.futures import ThreadPoolExecutor
import subprocess
import time
import unittest
from api_support import login, register, request, root_login
from proposal_support import checked, decide, root_proposal


class CommentsReportsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = root_login()
        cls.reviewers = []
        for _ in range(2):
            user = register("comment_reviewer")
            checked("PUT", "/users/" + user["id"] + "/role", {"role": "moderator"}, cls.root["access_token"])
            cls.reviewers.append(login(user["login"]))

    def setUp(self):
        self.author = login(register("comment_author")["login"])
        self.token = self.author["access_token"]
        self.other = login(register("comment_other")["login"])["access_token"]
        self.proposal = root_proposal(self.token)
        decide(self.proposal, self.root)
        self.article = checked("GET", "/nodes/" + self.proposal["slug"] + "/translations/en")
        self.path = "/translations/" + self.article["translation_id"] + "/comments"

    def comment(self, parent=None, token=None):
        return checked(
            "POST",
            self.path,
            {"text": "A thoughtful observation", "parent_id": parent},
            token or self.token,
            201,
        )

    def batches(self, path):
        items = []
        cursor = ""
        while True:
            batch = checked("GET", path + "?limit=2" + ("&after=" + cursor if cursor else ""))
            items.extend(batch["items"])
            cursor = batch["next_cursor"]
            if not cursor:
                return items

    def test_cursor_nesting_soft_delete_and_permissions(self):
        top = [self.comment() for _ in range(5)]
        replies = [self.comment(top[0]["id"]) for _ in range(5)]
        self.assertEqual([x["id"] for x in top], [x["id"] for x in self.batches(self.path)])
        self.assertEqual(
            [x["id"] for x in replies],
            [x["id"] for x in self.batches("/comments/" + top[0]["id"] + "/replies")],
        )
        self.assertEqual(
            400, request("GET", "/comments/" + top[0]["id"] + "/replies?after=" + top[1]["id"])[0]
        )
        path = "/comments/" + top[0]["id"]
        self.assertEqual(403, request("PATCH", path, {"text": "Changed"}, self.other)[0])
        self.assertEqual(403, request("DELETE", path, token=self.other)[0])
        self.assertEqual(
            403, request("PATCH", path, {"text": "Forbidden"}, self.reviewers[0]["access_token"])[0]
        )
        changed = checked("PATCH", path, {"text": "An updated observation"}, self.token)
        self.assertEqual("An updated observation", changed["text"])
        deadline = time.monotonic() + 10
        while not any(
            item["action"] == "comment.edited" and item["target"] == top[0]["id"]
            for item in checked("GET", "/audit?limit=100", token=self.token)["items"]
        ):
            self.assertLess(time.monotonic(), deadline, "Comment edit missing from audit")
            time.sleep(0.1)
        deep = replies[0]
        for _ in range(8):
            deep = self.comment(deep["id"])
        checked("DELETE", path, token=self.reviewers[0]["access_token"], expected=204)
        placeholder = self.batches(self.path)[0]
        self.assertTrue(placeholder["deleted"])
        self.assertIsNone(placeholder["text"])
        self.assertTrue(placeholder["has_replies"])
        self.assertEqual(5, len(self.batches(path + "/replies")))
        self.assertEqual(
            409, request("POST", self.path, {"text": "Late reply", "parent_id": top[0]["id"]}, self.token)[0]
        )
        self.assertNotIn("reply_count", placeholder)
        self.assertEqual(400, request("GET", self.path + "?after=" + replies[0]["id"])[0])

    def test_report_queue_expiry_and_deletion_event(self):
        body = {"type": "node_deletion", "target_id": self.article["node_id"]}
        self.assertEqual(400, request("POST", "/reports", body, self.token)[0])
        reports = [
            checked("POST", "/reports", dict(body, reason="Duplicate leaf"), self.token, 201)
            for _ in range(2)
        ]
        with ThreadPoolExecutor(max_workers=2) as pool:
            leased = list(
                pool.map(
                    lambda x: checked("POST", "/moderation/reports/next", {}, x["access_token"]),
                    self.reviewers,
                )
            )
        self.assertEqual({x["id"] for x in reports}, {x["id"] for x in leased})
        again = checked("POST", "/moderation/reports/next", {}, self.reviewers[0]["access_token"])
        self.assertEqual(leased[0]["id"], again["id"])
        route = "/moderation/reports/" + leased[0]["id"] + "/resolve"
        self.assertEqual(
            409, request("POST", route, {"accepted": True}, self.reviewers[1]["access_token"])[0]
        )
        statement = (
            "UPDATE reports SET lease_until=now()-interval '1 second' WHERE id='" + leased[0]["id"] + "'"
        )
        subprocess.run(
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
                "report_service",
                "-v",
                "ON_ERROR_STOP=1",
                "-c",
                statement,
            ],
            check=True,
            capture_output=True,
        )
        self.assertEqual(
            409, request("POST", route, {"accepted": True}, self.reviewers[0]["access_token"])[0]
        )
        checked(
            "POST",
            "/moderation/reports/" + leased[1]["id"] + "/resolve",
            {"accepted": True},
            self.reviewers[1]["access_token"],
        )
        reissued = checked("POST", "/moderation/reports/next", {}, self.reviewers[1]["access_token"])
        self.assertEqual(leased[0]["id"], reissued["id"])
        checked(
            "POST",
            route,
            {"accepted": False, "reason": "Duplicate report"},
            self.reviewers[1]["access_token"],
        )
        deadline = time.monotonic() + 10
        while request("GET", "/nodes/" + self.proposal["slug"])[0] != 404:
            self.assertLess(time.monotonic(), deadline, "Deletion event not consumed")
            time.sleep(0.1)
        own = checked("GET", "/reports/me", token=self.token)["items"]
        self.assertEqual({"accepted", "rejected"}, {x["status"] for x in own})
        self.assertEqual([], checked("GET", "/reports/me", token=self.other)["items"])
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
                "-Atc",
                "SELECT count(*) FROM versions WHERE translation_id='" + self.article["translation_id"] + "'",
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        self.assertEqual("1", result.stdout.strip())
