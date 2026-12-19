import uuid
from api_support import request


def checked(method, path, body=None, token=None, expected=200):
    status, result = request(method, path, body, token)
    if status != expected:
        raise AssertionError(method + " " + path + ": " + str(status) + " " + str(result))
    return result


def propose(token, **fields):
    return checked("POST", "/proposals", fields, token, expected=201)


def root_proposal(token, title="Testing universe"):
    return propose(
        token,
        type="new_root",
        slug="test-" + uuid.uuid4().hex,
        title=title,
        language="en",
        markdown="Original research\n",
    )


def lease(proposal, moderator):
    existing = checked("GET", "/proposals/" + proposal["id"], token=moderator["access_token"])
    if existing.get("moderator_id") == moderator["user"]["id"] and existing.get("lease_until"):
        return existing
    next_item = checked("POST", "/moderation/proposals/next", {}, moderator["access_token"])
    if not next_item or next_item["id"] != proposal["id"]:
        raise AssertionError("Unexpected moderation queue item: " + str(next_item and next_item["id"]))
    return next_item


def decide(proposal, moderator, approve=True):
    lease(proposal, moderator)
    return checked(
        "POST",
        "/moderation/proposals/" + proposal["id"] + ("/approve" if approve else "/reject"),
        {},
        moderator["access_token"],
    )
