import base64
import hashlib
import hmac
import http.client
import json
import subprocess
import time
import unittest
import urllib.error
import urllib.request
import uuid
from api_support import BASE_URL, CONFIG, login, register, request, root_login


def signed_claims(token, **updates):
    header, payload, signature = token.split(".")
    claims = json.loads(base64.urlsafe_b64decode(payload + "=" * (-len(payload) % 4)))
    claims.update(updates)
    encode = lambda value: base64.urlsafe_b64encode(value).rstrip(b"=").decode()
    payload = encode(json.dumps(claims, separators=(",", ":")).encode())
    content = header + "." + payload
    return (
        content
        + "."
        + encode(hmac.new(CONFIG["JWT_SECRET"].encode(), content.encode(), hashlib.sha256).digest())
    )


class GatewayApiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = root_login()
        cls.user = register("gateway")
        cls.session = login(cls.user["login"])
        suffix = uuid.uuid4().hex[:12]
        cls.container = "lorebase-gateway-check-" + suffix
        command = [
            "docker",
            "compose",
            "run",
            "--rm",
            "-d",
            "--no-deps",
            "--name",
            cls.container,
            "-p",
            "127.0.0.1::8080",
            "-e",
            "RATE_LIMIT_REQUESTS=4",
            "-e",
            "RATE_LIMIT_WINDOW_SECONDS=3600",
            "-e",
            "RATE_LIMIT_PREFIX=test_" + suffix,
            "-e",
            "NOTIFICATION_SERVICE_URL=http://127.0.0.1:18081",
            "gateway",
            "/app/bin/gateway_fixture",
        ]
        for service, port in (
            ("USER_SERVICE", 18082),
            ("ARTICLE_SERVICE", 18083),
            ("COMMENT_SERVICE", 18084),
            ("REPORT_SERVICE", 18085),
        ):
            command[-2:-2] = ["-e", service + "_URL=http://127.0.0.1:" + str(port)]
        subprocess.run(command, check=True, capture_output=True, text=True, timeout=40)
        cls.addClassCleanup(
            lambda: subprocess.run(
                ["docker", "stop", "-t", "5", cls.container], capture_output=True, timeout=15
            )
        )
        address = subprocess.run(
            ["docker", "port", cls.container, "8080/tcp"], check=True, capture_output=True, text=True
        ).stdout.strip()
        cls.fixture = "http://" + address
        deadline = time.monotonic() + 15
        while True:
            try:
                with urllib.request.urlopen(cls.fixture + "/health", timeout=2) as response:
                    if response.status == 200:
                        break
            except (urllib.error.URLError, OSError):
                if time.monotonic() >= deadline:
                    logs = subprocess.run(
                        ["docker", "logs", cls.container], capture_output=True, text=True
                    ).stdout[-1000:]
                    raise AssertionError("Gateway fixture did not start: " + logs)
                time.sleep(0.1)

    def check(self, expected, response):
        status, body = response
        self.assertEqual(expected, status, str(body) if status != expected else "")
        return body

    def test_authentication_claims_and_spoofed_headers(self):
        self.check(401, request("GET", "/users/me"))
        self.check(200, request("GET", "/users/me", token=self.session["access_token"]))
        self.check(200, request("GET", "/users/" + self.user["id"]))
        self.check(
            401,
            request(
                "GET",
                "/users/me",
                headers={"X-User-Id": self.root["user"]["id"], "X-User-Role": "superadmin"},
            ),
        )
        profile = self.check(
            200,
            request(
                "GET",
                "/users/me",
                token=self.session["access_token"],
                headers={"X-User-Id": self.root["user"]["id"], "X-User-Role": "superadmin"},
            ),
        )
        self.assertEqual(self.user["id"], profile["id"])
        now = int(time.time())
        for token in (
            "invalid.token.value",
            signed_claims(self.session["access_token"], iat=now - 902, exp=now - 2),
            signed_claims(self.session["access_token"], aud="somebody-else"),
        ):
            self.check(401, request("GET", "/users/me", token=token))
        self.check(403, request("POST", "/moderation/proposals/next", {}, self.session["access_token"]))
        stripped = signed_claims(self.root["access_token"], permissions=[])
        self.check(403, request("POST", "/moderation/proposals/next", {}, stripped))
        self.check(
            403,
            request(
                "PUT",
                "/users/" + self.user["id"] + "/role",
                {"role": "moderator"},
                self.session["access_token"],
            ),
        )

    def test_routing_and_unavailable_services(self):
        user_id = self.user["id"]
        groups = {
            "user-service": [
                ("POST", "/auth/register"),
                ("POST", "/auth/login"),
                ("POST", "/auth/refresh"),
                ("POST", "/auth/logout"),
                ("GET", "/users/" + user_id),
                ("GET", "/users/me"),
                ("PATCH", "/users/me"),
                ("POST", "/users/me/avatar"),
                ("PUT", "/users/" + user_id + "/role"),
                ("POST", "/users/" + user_id + "/ban"),
                ("DELETE", "/users/" + user_id + "/ban"),
                ("GET", "/audit"),
                ("GET", "/users/me/edits"),
                ("GET", "/users"),
            ],
            "article-service": [
                ("GET", "/nodes"),
                ("GET", "/nodes/dragon"),
                ("GET", "/nodes/dragon/children"),
                ("GET", "/nodes/dragon/translations/en"),
                ("GET", "/nodes/dragon/translations/en/history"),
                ("GET", "/diff"),
                ("GET", "/search"),
                ("POST", "/proposals"),
                ("GET", "/proposals/1"),
                ("POST", "/proposals/1/images"),
                ("POST", "/moderation/proposals/next"),
                ("POST", "/moderation/proposals/1/approve"),
                ("POST", "/moderation/proposals/1/reject"),
            ],
            "comment-service": [
                ("GET", "/translations/1/comments"),
                ("GET", "/comments/1/replies"),
                ("POST", "/translations/1/comments"),
                ("PATCH", "/comments/1"),
                ("DELETE", "/comments/1"),
            ],
            "report-service": [
                ("POST", "/reports"),
                ("GET", "/reports/me"),
                ("POST", "/moderation/reports/next"),
                ("POST", "/moderation/reports/1/resolve"),
            ],
            "notification-service": [
                ("GET", "/notifications"),
                ("PATCH", "/notifications/1/read"),
                ("DELETE", "/notifications/1"),
            ],
        }
        for service, routes in groups.items():
            for method, path in routes:
                actor = str(uuid.uuid4())
                token = signed_claims(self.root["access_token"], sub=actor)
                req = urllib.request.Request(
                    self.fixture + path,
                    data=b"{}" if method != "GET" else None,
                    headers={"Authorization": "Bearer " + token, "Content-Type": "application/json"},
                    method=method,
                )
                with urllib.request.urlopen(req, timeout=10) as response:
                    result = json.load(response)
                    self.assertEqual(service, result["service"])
                    self.assertEqual(path, result["path"])
                    self.assertEqual(method, result["method"])
                    self.assertEqual(actor, result["actor"])
                    self.assertEqual("superadmin", result["role"])
        req = urllib.request.Request(
            self.fixture + "/search?q=unavailable",
            headers={
                "Authorization": "Bearer " + signed_claims(self.root["access_token"], sub=str(uuid.uuid4()))
            },
        )
        with self.assertRaises(urllib.error.HTTPError) as failure:
            urllib.request.urlopen(req, timeout=10)
        self.assertEqual(503, failure.exception.code)
        failure.exception.close()
        self.check(404, request("GET", "/unknown-endpoint"))
        self.check(405, request("DELETE", "/search"))

    def test_cors_and_request_size(self):
        origin = CONFIG["CORS_ORIGINS"].split(",")[0]
        preflight = urllib.request.Request(
            BASE_URL + "/users/me",
            headers={
                "Origin": origin,
                "Access-Control-Request-Method": "PATCH",
                "Access-Control-Request-Headers": "authorization,content-type",
            },
            method="OPTIONS",
        )
        with urllib.request.urlopen(preflight, timeout=10) as response:
            self.assertEqual(204, response.status)
            self.assertEqual(origin, response.headers["Access-Control-Allow-Origin"])
            self.assertIn("Authorization", response.headers["Access-Control-Allow-Headers"])
        unauthorized = urllib.request.Request(BASE_URL + "/audit", headers={"Origin": origin})
        try:
            urllib.request.urlopen(unauthorized, timeout=10)
            self.fail("Audit accepted without a token")
        except urllib.error.HTTPError as error:
            self.assertEqual(401, error.code)
            self.assertEqual(origin, error.headers["Access-Control-Allow-Origin"])
            error.close()
        self.check(403, request("GET", "/health", headers={"Origin": "https://untrusted.example"}))
        connection = http.client.HTTPConnection("127.0.0.1", int(CONFIG["GATEWAY_PORT"]), timeout=10)
        try:
            connection.putrequest("POST", "/auth/register")
            connection.putheader("Content-Type", "application/json")
            connection.putheader("Content-Length", int(CONFIG["GATEWAY_MAX_BODY_BYTES"]) + 1)
            connection.endheaders()
            response = connection.getresponse()
            self.assertEqual(413, response.status)
            response.read()
        finally:
            connection.close()

    def test_rate_limit_per_user_and_address(self):
        user = register("rate")
        token = login(user["login"])["access_token"]
        for attempt in range(5):
            req = urllib.request.Request(
                self.fixture + "/users/me", headers={"Authorization": "Bearer " + token}
            )
            try:
                with urllib.request.urlopen(req, timeout=10) as response:
                    self.assertLess(attempt, 4)
                    self.assertEqual(200, response.status)
            except urllib.error.HTTPError as error:
                self.assertEqual(4, attempt)
                self.assertEqual(429, error.code)
                self.assertEqual("3600", error.headers["Retry-After"])
                error.close()
        for attempt in range(4):
            req = urllib.request.Request(self.fixture + "/unknown-address-probe")
            try:
                urllib.request.urlopen(req, timeout=10)
                self.fail("Unknown route accepted")
            except urllib.error.HTTPError as error:
                self.assertEqual(429 if attempt == 3 else 404, error.code)
                error.close()

    def stream(self, token, last_event="41"):
        req = urllib.request.Request(
            self.fixture + "/notifications/stream",
            headers={"Authorization": "Bearer " + token, "Last-Event-ID": last_event},
        )
        response = urllib.request.urlopen(req, timeout=10)
        self.assertIn("text/event-stream", response.headers["Content-Type"])
        lines = []
        while True:
            line = response.readline().decode()
            self.assertTrue(line, "Stream ended before the first notification")
            if line == "\n":
                break
            lines.append(line)
        self.assertIn("id: 42\n", lines)
        data = next(line[6:] for line in lines if line.startswith("data: "))
        self.assertEqual(last_event, json.loads(data)["last"])
        return response, json.loads(data)

    def test_stream_closed_on_ban_and_token_expiry(self):
        response, data = self.stream(self.session["access_token"], "close")
        try:
            self.assertEqual("close", data["last"])
            self.assertEqual(b"", response.readline())
        finally:
            response.close()
        user = register("stream_ban")
        session = login(user["login"])
        response, data = self.stream(session["access_token"])
        self.assertEqual(user["id"], data["actor"])
        try:
            self.check(200, request("POST", "/users/" + user["id"] + "/ban", {}, self.root["access_token"]))
            for path in ("/users/me", "/nodes/missing", "/health"):
                self.check(403, request("GET", path, token=session["access_token"]))
            self.check(
                403,
                request(
                    "OPTIONS",
                    "/users/me",
                    token=session["access_token"],
                    headers={
                        "Access-Control-Request-Method": "GET",
                        "Origin": CONFIG["CORS_ORIGINS"].split(",")[0],
                    },
                ),
            )
            deadline = time.monotonic() + 5
            while response.readline():
                self.assertLess(time.monotonic(), deadline, "Banned user stream remained open")
        finally:
            response.close()
            self.check(
                200, request("DELETE", "/users/" + user["id"] + "/ban", token=self.root["access_token"])
            )
        fresh = register("stream_expiry")
        token = login(fresh["login"])["access_token"]
        now = int(time.time())
        response, data = self.stream(signed_claims(token, iat=now, exp=now + 3))
        deadline = time.monotonic() + 6
        try:
            while response.readline():
                self.assertLess(time.monotonic(), deadline, "Expired token stream remained open")
        finally:
            response.close()


if __name__ == "__main__":
    unittest.main(verbosity=2)
