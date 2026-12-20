import json
import os
import time
import urllib.error
import urllib.request
import uuid
from pathlib import Path

CONFIG = dict(
    line.split("=", 1)
    for line in (Path(__file__).resolve().parents[1] / ".env").read_text().splitlines()
    if line and not line.startswith("#")
)
BASE_URL = os.environ.get("LORE_TEST_URL", "http://127.0.0.1:" + CONFIG["GATEWAY_PORT"])
PASSWORD = "LoreTestPassword_2026"


def request(method, path, body=None, token=None, headers=None, retry=True):
    data = None if body is None else json.dumps(body).encode()
    values = {"Content-Type": "application/json"}
    if token:
        values["Authorization"] = "Bearer " + token
    values.update(headers or {})
    req = urllib.request.Request(BASE_URL + path, data=data, headers=values, method=method)
    try:
        with urllib.request.urlopen(req, timeout=25) as response:
            raw = response.read()
            return response.status, json.loads(raw) if raw else None
    except urllib.error.HTTPError as error:
        raw = error.read()
        error.close()
        try:
            result = json.loads(raw)
        except ValueError:
            result = {"error": raw.decode(errors="replace")[:200]}
        if error.code == 429 and result.get("error") == "rate_limit_exceeded" and retry:
            time.sleep(min(60, max(1, int(error.headers.get("Retry-After", "60")))))
            return request(method, path, body, token, headers, False)
        return error.code, result


def login(name, password=PASSWORD):
    status, result = request("POST", "/auth/login", {"login": name, "password": password})
    if status != 200:
        raise AssertionError("login failed: " + str(status) + " " + str(result))
    return result


def register(prefix="test"):
    name = prefix + "_" + uuid.uuid4().hex[:16]
    status, result = request("POST", "/auth/register", {"login": name, "password": PASSWORD})
    if status != 201:
        raise AssertionError("registration failed: " + str(status) + " " + str(result))
    return result


def root_login():
    return login(CONFIG["SUPERADMIN_LOGIN"], CONFIG["SUPERADMIN_PASSWORD"])
