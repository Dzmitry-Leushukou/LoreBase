import datetime
import json
import subprocess
import time
import unittest
import urllib.request
import uuid
from api_support import BASE_URL, login, register, request, root_login
from proposal_support import checked, decide, root_proposal


def eventually(predicate):
    deadline = time.monotonic() + 10
    while True:
        value = predicate()
        if value:
            return value
        if time.monotonic() >= deadline:
            raise AssertionError("Notification was not delivered")
        time.sleep(0.1)


class NotificationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = root_login()

    def setUp(self):
        self.user = login(register("notification")["login"])
        self.token = self.user["access_token"]

    def items(self, token=None):
        return checked("GET", "/notifications", token=token or self.token)["items"]

    def stream(self, after=None):
        headers = {"Authorization": "Bearer " + self.token}
        if after:
            headers["Last-Event-ID"] = after
        response = urllib.request.urlopen(
            urllib.request.Request(BASE_URL + "/notifications/stream", headers=headers), timeout=12
        )
        self.addCleanup(response.close)
        self.assertEqual("text/event-stream", response.headers.get_content_type())
        self.assertEqual(b": connected\n", response.readline())
        self.assertEqual(b"\n", response.readline())
        return response

    def event(self, response):
        values = {}
        while True:
            line = response.readline().decode()
            self.assertTrue(line, "Stream ended before event")
            line = line.strip()
            if not line:
                if "data" in values:
                    result = json.loads(values["data"])
                    self.assertEqual(result["id"], values["id"])
                    return result
                values = {}
            elif not line.startswith(":"):
                key, value = line.split(":", 1)
                values[key] = value.strip()

    def test_approval_live_replay_and_ownership(self):
        proposal = root_proposal(self.token)
        stream = self.stream()
        decide(proposal, self.root)
        first = self.event(stream)
        self.assertEqual("edit_approved", first["type"])
        self.assertEqual(proposal["id"], first["object_id"])
        self.assertIn(first["id"], {x["id"] for x in self.items()})
        stream.close()
        rejected = root_proposal(self.token)
        decide(rejected, self.root, False)
        eventually(lambda: len(self.items()) == 2)
        replay = self.stream(first["id"])
        second = self.event(replay)
        self.assertEqual("edit_rejected", second["type"])
        self.assertEqual(rejected["id"], second["object_id"])
        outsider = login(register("notification_other")["login"])["access_token"]
        self.assertEqual([], self.items(outsider))
        path = "/notifications/" + first["id"]
        self.assertEqual(404, request("PATCH", path + "/read", {}, outsider)[0])
        self.assertEqual(404, request("DELETE", path, token=outsider)[0])
        checked("PATCH", path + "/read", {}, self.token, 204)
        self.assertTrue(next(x for x in self.items() if x["id"] == first["id"])["read"])
        checked("DELETE", path, token=self.token, expected=204)
        self.assertEqual([second["id"]], [x["id"] for x in self.items()])
        replay.close()
        replay_after_delete = self.stream(first["id"])
        self.assertEqual(second["id"], self.event(replay_after_delete)["id"])

    def test_event_idempotency_and_opaque_payload(self):
        event_id = str(uuid.uuid4())
        data = {
            "recipient": self.user["user"]["id"],
            "nested": {"preserved": [1, "two"]},
            "actor_role": "user",
        }
        event = {
            "id": event_id,
            "type": "comment.reply.created",
            "actor": str(uuid.uuid4()),
            "target": str(uuid.uuid4()),
            "time": datetime.datetime.now(datetime.timezone.utc).isoformat(),
            "data": data,
        }
        line = json.dumps(event) + "\n"
        subprocess.run(
            ["docker", "compose", "exec", "-T", "notification-service", "/app/bin/notification_fixture"],
            input=line + line,
            text=True,
            capture_output=True,
            check=True,
        )
        items = eventually(lambda: self.items())
        self.assertEqual(1, len(items))
        self.assertEqual(event_id, items[0]["id"])
        self.assertEqual(data, items[0]["data"])
        self.assertEqual("comment_reply", items[0]["type"])
        receipt = subprocess.run(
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
                "notification_service",
                "-Atc",
                "SELECT count(*) FROM event_receipts WHERE event_id='" + event_id + "'",
            ],
            capture_output=True,
            text=True,
            check=True,
        )
        self.assertEqual("1", receipt.stdout.strip())
