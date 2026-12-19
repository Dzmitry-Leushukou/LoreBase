import base64
import json
import subprocess
import time
import unittest
import urllib.error
import urllib.request
from api_support import PASSWORD, login, register, request, root_login


class UserApiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = root_login()
        cls.actors = {"superadmin": cls.root}
        for role in ("user", "moderator", "admin"):
            user = register("actor_" + role)
            if role != "user":
                status, body = request(
                    "PUT", "/users/" + user["id"] + "/role", {"role": role}, cls.root["access_token"]
                )
                if status != 200:
                    raise AssertionError("fixture role assignment failed: " + str(body))
            cls.actors[role] = login(user["login"])

    def check(self, expected, response):
        status, body = response
        self.assertEqual(expected, status, str(body) if status != expected else "")
        return body

    def test_audit_visibility(self):
        expected = {actor["user"]["id"] for actor in self.actors.values()}
        deadline = time.monotonic() + 10
        while True:
            items = self.check(200, request("GET", "/audit?limit=100", token=self.root["access_token"]))[
                "items"
            ]
            if expected <= {item["actor_id"] for item in items if item["action"] == "user.logged_in"}:
                break
            self.assertLess(time.monotonic(), deadline, "audit events did not arrive")
            time.sleep(0.1)
        allowed = {
            "user": {"user"},
            "moderator": {"user", "moderator"},
            "admin": {"user", "moderator", "admin"},
            "superadmin": {"user", "moderator", "admin", "superadmin"},
        }
        for role, actor in self.actors.items():
            items = self.check(200, request("GET", "/audit?limit=100", token=actor["access_token"]))["items"]
            self.assertTrue(items)
            self.assertTrue({item["actor_role"] for item in items} <= allowed[role])
            self.assertTrue(any(item["actor_id"] == actor["user"]["id"] for item in items))
            if role == "user":
                self.assertTrue(all(item["actor_id"] == actor["user"]["id"] for item in items))
            else:
                self.assertTrue(allowed[role] <= {item["actor_role"] for item in items})

    def test_user_list(self):
        self.check(403, request("GET", "/users", token=self.actors["user"]["access_token"]))
        login = self.actors["moderator"]["user"]["login"]
        found = self.check(
            200,
            request("GET", "/users?q=" + login.upper()[2:], token=self.actors["moderator"]["access_token"]),
        )["items"]
        self.assertIn(login, [item["login"] for item in found])
        self.assertTrue(all("password" not in item for item in found))
        first = self.check(200, request("GET", "/users?limit=1", token=self.root["access_token"]))
        self.assertEqual(1, len(first["items"]))
        following = self.check(
            200,
            request("GET", "/users?limit=1&after=" + first["next_cursor"], token=self.root["access_token"]),
        )["items"]
        self.assertNotEqual(first["items"][0]["id"], following[0]["id"])

    def test_avatar(self):
        user = register("avatar")
        token = login(user["login"])["access_token"]
        content = base64.b64decode(
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+aH1kAAAAASUVORK5CYII="
        )
        upload = self.check(
            200, request("POST", "/users/me/avatar", {"size": len(content), "format": "png"}, token)
        )

        def put(data):
            return urllib.request.urlopen(
                urllib.request.Request(
                    upload["url"], data=data, headers={"Content-Type": "image/png"}, method="PUT"
                ),
                timeout=20,
            )

        with self.assertRaises(urllib.error.HTTPError) as rejected:
            put(content + b"x")
        self.assertEqual(403, rejected.exception.code)
        rejected.exception.close()
        with put(content) as response:
            self.assertEqual(200, response.status)
        profile = self.check(200, request("PATCH", "/users/me", {"avatar_key": upload["key"]}, token))
        self.assertEqual(upload["public_url"], profile["avatar_url"])
        with urllib.request.urlopen(profile["avatar_url"], timeout=20) as response:
            self.assertEqual(content, response.read())
        self.check(
            403,
            request("PATCH", "/users/me", {"avatar_key": upload["key"]}, self.actors["user"]["access_token"]),
        )
        content = b"this is not an image"
        upload = self.check(
            200, request("POST", "/users/me/avatar", {"size": len(content), "format": "png"}, token)
        )
        with put(content):
            pass
        self.check(400, request("PATCH", "/users/me", {"avatar_key": upload["key"]}, token))
        self.check(400, request("POST", "/users/me/avatar", {"size": 20971521, "format": "png"}, token))

    def test_ban(self):
        user = register("banned")
        session = login(user["login"])
        token = self.actors["moderator"]["access_token"]
        path = "/users/" + user["id"] + "/ban"
        self.assertTrue(self.check(200, request("POST", path, {}, token))["banned"])

        def ban_key():
            return subprocess.run(
                ["docker", "compose", "exec", "-T", "redis", "redis-cli", "EXISTS", "ban:" + user["id"]],
                capture_output=True,
                text=True,
                check=True,
            ).stdout.strip()

        self.assertEqual("1", ban_key())
        self.check(403, request("POST", "/auth/login", {"login": user["login"], "password": PASSWORD}))
        self.check(403, request("GET", "/users/me", token=session["access_token"]))
        self.check(401, request("POST", "/auth/refresh", {"refresh_token": session["refresh_token"]}))
        for role in ("moderator", "admin"):
            self.check(403, request("POST", "/users/" + self.actors[role]["user"]["id"] + "/ban", {}, token))
        self.assertFalse(self.check(200, request("DELETE", path, token=token))["banned"])
        self.assertEqual("0", ban_key())
        self.assertEqual(user["id"], login(user["login"])["user"]["id"])

    def test_profile_password(self):
        user = register("profile")
        session = login(user["login"])
        token = session["access_token"]
        self.check(
            403,
            request(
                "PATCH", "/users/me", {"password": "ChangedPassword2026", "current_password": "wrong"}, token
            ),
        )
        name = "renamed_" + user["id"].replace("-", "")[:20]
        self.assertEqual(
            name, self.check(200, request("PATCH", "/users/me", {"login": name}, token))["login"]
        )
        self.assertEqual(name, self.check(200, request("GET", "/users/" + user["id"]))["login"])
        self.assertTrue(
            self.check(
                200,
                request(
                    "PATCH",
                    "/users/me",
                    {"password": "ChangedPassword2026", "current_password": PASSWORD},
                    token,
                ),
            )["reauthenticate"]
        )
        self.check(401, request("GET", "/users/me", token=token))
        self.check(401, request("POST", "/auth/refresh", {"refresh_token": session["refresh_token"]}))
        self.check(401, request("POST", "/auth/login", {"login": name, "password": PASSWORD}))
        self.assertEqual(user["id"], login(name, "ChangedPassword2026")["user"]["id"])

    def test_refresh_theft_and_logout(self):
        user = register("rotation")
        self.check(
            409, request("POST", "/auth/register", {"login": user["login"].upper(), "password": PASSWORD})
        )
        self.check(
            401, request("POST", "/auth/login", {"login": user["login"], "password": "wrong-password"})
        )
        first = login(user["login"])
        second = login(user["login"])
        encoded = first["access_token"].split(".")[1]
        claims = json.loads(base64.urlsafe_b64decode(encoded + "=" * (-len(encoded) % 4)))
        self.assertEqual(900, claims["exp"] - claims["iat"])
        self.assertEqual("user", claims["role"])
        self.assertIn("content.propose", claims["permissions"])
        rotated = self.check(200, request("POST", "/auth/refresh", {"refresh_token": first["refresh_token"]}))
        self.assertNotEqual(first["refresh_token"], rotated["refresh_token"])
        self.assertEqual(
            "refresh_token_reuse",
            self.check(401, request("POST", "/auth/refresh", {"refresh_token": first["refresh_token"]}))[
                "error"
            ],
        )
        for session in (second, rotated):
            self.check(401, request("POST", "/auth/refresh", {"refresh_token": session["refresh_token"]}))
            self.check(401, request("GET", "/users/me", token=session["access_token"]))
        fresh = login(user["login"])
        self.check(
            200,
            request("POST", "/auth/logout", {"refresh_token": fresh["refresh_token"]}, fresh["access_token"]),
        )
        self.check(401, request("POST", "/auth/refresh", {"refresh_token": fresh["refresh_token"]}))

    def test_role_hierarchy(self):
        user = register("promotion")
        path = "/users/" + user["id"] + "/role"
        admin = self.actors["admin"]["access_token"]
        self.check(403, request("PUT", path, {"role": "moderator"}, self.actors["moderator"]["access_token"]))
        self.check(403, request("PUT", path, {"role": "admin"}, admin))
        for role in ("moderator", "user"):
            self.assertEqual(role, self.check(200, request("PUT", path, {"role": role}, admin))["role"])
        self.assertEqual(
            "admin",
            self.check(200, request("PUT", path, {"role": "admin"}, self.root["access_token"]))["role"],
        )
        self.check(403, request("PUT", path, {"role": "user"}, admin))
        self.check(403, request("PUT", path, {"role": "superadmin"}, self.root["access_token"]))
        self.check(
            403,
            request(
                "PUT",
                "/users/" + self.root["user"]["id"] + "/role",
                {"role": "admin"},
                self.root["access_token"],
            ),
        )
        self.assertEqual(
            "user", self.check(200, request("PUT", path, {"role": "user"}, self.root["access_token"]))["role"]
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
