"""Helpers for the API tests: HTTP calls, Mini App initData signing and SQL
seeding. Started by scripts/test-api.sh, which exports the VDAILY_* variables.
Standard library only."""

import hashlib
import hmac
import json
import os
import subprocess
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid

API_URL = os.environ.get("VDAILY_API_URL", "http://127.0.0.1:8080")
INTERNAL_SECRET = os.environ.get("INTERNAL_API_SECRET", "")
BOT_TOKEN = os.environ.get("TELEGRAM_BOT_TOKEN", "")


class Response:
    def __init__(self, status, headers, body):
        self.status = status
        self.headers = headers
        self.body = body

    def json(self):
        return json.loads(self.body)


def request(method, path, body=None, headers=None, raw=None):
    """Send one request and return a Response for any status, 4xx/5xx included."""
    data = raw
    hdrs = dict(headers or {})
    if body is not None:
        data = json.dumps(body).encode()
        hdrs.setdefault("Content-Type", "application/json")
    req = urllib.request.Request(API_URL + path, data=data, method=method, headers=hdrs)
    try:
        with urllib.request.urlopen(req, timeout=30) as resp:
            return Response(resp.status, resp.headers, resp.read())
    except urllib.error.HTTPError as err:
        with err:
            return Response(err.code, err.headers, err.read())


def internal(method, path, body=None, token=None, **kw):
    """Call /v1/internal/* as the tgbot."""
    hdrs = {"X-Internal-Token": INTERNAL_SECRET if token is None else token}
    hdrs.update(kw.pop("headers", {}))
    return request(method, path, body, headers=hdrs, **kw)


def init_data(tg_id, first_name="Test", auth_date=None, token=None, tamper=False):
    """Build Telegram.WebApp.initData signed like Telegram does (NFR-09)."""
    fields = {
        "auth_date": str(int(time.time()) if auth_date is None else auth_date),
        "query_id": "AAH-test",
        "user": json.dumps({"id": tg_id, "first_name": first_name}, separators=(",", ":")),
    }
    check = "\n".join(f"{k}={fields[k]}" for k in sorted(fields))
    secret = hmac.new(b"WebAppData", (BOT_TOKEN if token is None else token).encode(), hashlib.sha256).digest()
    fields["hash"] = hmac.new(secret, check.encode(), hashlib.sha256).hexdigest()
    if tamper:
        fields["user"] = fields["user"].replace(str(tg_id), str(tg_id + 1))
    return urllib.parse.urlencode(fields)


def app(method, path, tg_id, body=None, **kw):
    """Call /v1/app/* as the Mini App of Telegram user tg_id."""
    hdrs = {"Authorization": "tma " + init_data(tg_id)}
    hdrs.update(kw.pop("headers", {}))
    return request(method, path, body, headers=hdrs, **kw)


def compose(*args, stdin=None):
    """Run `docker compose <args>` on the test stack and return stdout."""
    cmd = ["docker", "compose", "-p", os.environ["VDAILY_COMPOSE_PROJECT"],
           "--env-file", os.environ["VDAILY_COMPOSE_ENV_FILE"], "--profile", "bot"]
    for path in os.environ["VDAILY_COMPOSE_FILES"].split(":"):
        cmd += ["-f", path]
    out = subprocess.run(cmd + list(args), input=stdin, capture_output=True, text=True, check=False)
    if out.returncode != 0:
        raise RuntimeError(f"docker compose {args[0]} failed: {out.stderr}")
    return out.stdout


def psql(sql):
    """Run SQL in the test database and return stdout (tab-separated rows)."""
    return compose("exec", "-T", "postgres",
                   "psql", "-v", "ON_ERROR_STOP=1", "-qAt", "-F", "\t",
                   "-U", os.environ.get("POSTGRES_USER", "vdaily"),
                   "-d", os.environ.get("POSTGRES_DB", "vdaily"), stdin=sql).strip()


FAKE_TELEGRAM_URL = os.environ.get("VDAILY_FAKE_TELEGRAM_URL", "http://127.0.0.1:8081")
FAKE_STT_URL = os.environ.get("VDAILY_FAKE_STT_URL", "http://127.0.0.1:8000")
FAKE_LLM_URL = os.environ.get("VDAILY_FAKE_LLM_URL", "http://127.0.0.1:8000")


def stt_count():
    """How many transcriptions fake_stt.py was asked for so far."""
    with urllib.request.urlopen(FAKE_STT_URL + "/control/count", timeout=10) as resp:
        return json.loads(resp.read())["count"]


def llm_count():
    """How many completions fake_llm.py was asked for so far."""
    with urllib.request.urlopen(FAKE_LLM_URL + "/control/count", timeout=10) as resp:
        return json.loads(resp.read())["count"]


def llm_last():
    """The last request fake_llm.py received: {"body": ..., "authorization": ...}."""
    with urllib.request.urlopen(FAKE_LLM_URL + "/control/last", timeout=10) as resp:
        return json.loads(resp.read())


def text_draft(tg_id, text):
    """POST /v1/internal/drafts as the tgbot."""
    return internal("POST", "/v1/internal/drafts", {"tg_id": tg_id, "text": text})


def llm_answer(*items):
    """A fake_llm.py message whose answer is these items: (category, fields[, question])."""
    out = []
    for item in items:
        category, fields = item[0], item[1]
        out.append({"category": category, "fields": fields, "question": item[2] if len(item) > 2 else None})
    return "LLM:JSON " + json.dumps({"items": out}, ensure_ascii=False)


def voice(tg_id, data=b"OggS-fake", with_file=True, duration="3"):
    """POST /v1/internal/drafts/voice as multipart/form-data, like the tgbot."""
    boundary = uuid.uuid4().hex
    body = (f'--{boundary}\r\nContent-Disposition: form-data; name="tg_id"\r\n\r\n{tg_id}\r\n'
            f'--{boundary}\r\nContent-Disposition: form-data; name="duration_sec"\r\n\r\n{duration}\r\n').encode()
    if with_file:
        body += (f'--{boundary}\r\nContent-Disposition: form-data; name="file"; filename="voice.ogg"\r\n'
                 f'Content-Type: application/octet-stream\r\n\r\n').encode() + data + b"\r\n"
    body += f"--{boundary}--\r\n".encode()
    return internal("POST", "/v1/internal/drafts/voice", raw=body,
                    headers={"Content-Type": f"multipart/form-data; boundary={boundary}"})


class FakeTelegram:
    """Control side of fake_telegram.py: feed updates to the tgbot and read
    the Bot API calls it made."""

    def __init__(self):
        self.seen = len(self.calls_since(0))

    @staticmethod
    def calls_since(since):
        with urllib.request.urlopen(f"{FAKE_TELEGRAM_URL}/control/calls?since={since}", timeout=10) as resp:
            return json.loads(resp.read())

    @staticmethod
    def push(update):
        req = urllib.request.Request(FAKE_TELEGRAM_URL + "/control/updates", data=json.dumps(update).encode(),
                                     method="POST", headers={"Content-Type": "application/json"})
        with urllib.request.urlopen(req, timeout=10) as resp:
            return json.loads(resp.read())

    def wait_calls(self, count, timeout=20):
        """Wait until the bot made `count` new Bot API calls; return them."""
        deadline = time.time() + timeout
        while True:
            calls = self.calls_since(self.seen)
            if len(calls) >= count or time.time() > deadline:
                self.seen += len(calls)
                return calls
            time.sleep(0.2)


def message(tg_id, text=None, **extra):
    """A private-chat message update from Telegram user tg_id."""
    msg = {"message_id": 1, "from": {"id": tg_id, "first_name": "Тест", "language_code": "ru"},
           "chat": {"id": tg_id, "type": "private"}, "date": int(time.time())}
    if text is not None:
        msg["text"] = text
    msg.update(extra)
    return {"message": msg}


def start_user(tg_id, timezone=None):
    """Register a user through the bot API; optionally set the timezone."""
    resp = internal("POST", "/v1/internal/users/start", {"tg_id": tg_id, "first_name": "Тест"})
    assert resp.status in (200, 201), resp.body
    if timezone:
        resp = internal("PUT", f"/v1/internal/users/{tg_id}/timezone", {"timezone": timezone})
        assert resp.status == 200, resp.body
    return resp.json()


def seed_draft(tg_id, items, status="proposed", source="text", expired=False, expired_minutes=1):
    """Insert a draft with items for tg_id the way extraction (I05) will.
    items: [(category, fields_dict)] or [(category, fields_dict, missing_list)].
    Returns (draft_id, [item_id, ...])."""
    decided = "now()" if status in ("saved", "cancelled") else "NULL"
    # Inserted unexpired: the purge job (every second in tests) must not drop
    # the draft between this statement and its items. Expired at the end.
    draft_id = psql(
        f"INSERT INTO drafts (user_id, source, status, input_text, decided_at) "
        f"SELECT id, '{source}', '{status}', 'seed', {decided} FROM users WHERE tg_id = {tg_id} RETURNING id")
    item_ids = []
    for pos, item in enumerate(items):
        category, fields = item[0], json.dumps(item[1], ensure_ascii=False).replace("'", "''")
        missing = "{" + ",".join(item[2]) + "}" if len(item) > 2 else "{}"
        item_ids.append(psql(
            f"INSERT INTO draft_items (draft_id, position, proposed_category, proposed_fields, category, fields, missing) "
            f"VALUES ('{draft_id}', {pos}, '{category}', '{fields}', '{category}', '{fields}', '{missing}') RETURNING id"))
    if expired:
        psql(f"UPDATE drafts SET expires_at = now() - interval '{expired_minutes} minutes' WHERE id = '{draft_id}'")
    return draft_id, item_ids
