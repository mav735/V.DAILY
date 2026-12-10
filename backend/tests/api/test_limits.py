"""Limits and protection (I12): the 1000-character limit (FR-27), uniform
errors, rate limits, headers, purge of expired drafts."""

import time
import unittest
import uuid

import vdaily


def drafts_of(tg_id):
    return int(vdaily.psql(f"SELECT count(*) FROM drafts d JOIN users u ON u.id = d.user_id WHERE u.tg_id = {tg_id}"))


def voice(tg_id, data=b"OggS-fake", with_file=True):
    """multipart/form-data body like the tgbot sends."""
    boundary = uuid.uuid4().hex
    parts = [f'--{boundary}\r\nContent-Disposition: form-data; name="tg_id"\r\n\r\n{tg_id}\r\n',
             f'--{boundary}\r\nContent-Disposition: form-data; name="duration_sec"\r\n\r\n3\r\n']
    body = "".join(parts).encode()
    if with_file:
        body += (f'--{boundary}\r\nContent-Disposition: form-data; name="file"; filename="voice.ogg"\r\n'
                 f'Content-Type: application/octet-stream\r\n\r\n').encode() + data + b"\r\n"
    body += f"--{boundary}--\r\n".encode()
    return vdaily.internal("POST", "/v1/internal/drafts/voice", raw=body,
                           headers={"Content-Type": f"multipart/form-data; boundary={boundary}"})


class MessageLimitTest(unittest.TestCase):
    tg_id = 740001

    @classmethod
    def setUpClass(cls):
        vdaily.start_user(cls.tg_id, "Europe/Moscow")

    def text(self, text, tg_id=None):
        return vdaily.internal("POST", "/v1/internal/drafts", {"tg_id": tg_id or self.tg_id, "text": text})

    def test_1000_passes_1001_is_refused_without_a_draft(self):
        ok = self.text("я" * 1000)
        self.assertNotEqual(ok.status, 422)  # passes the limit; extraction (I05) answers next
        too_long = self.text("я" * 1001)
        self.assertEqual(too_long.status, 422)
        self.assertEqual(too_long.json()["code"], "MESSAGE_TOO_LONG")
        self.assertEqual(self.text("😀" * 1000).status, ok.status)
        self.assertEqual(self.text("😀" * 1001).json()["code"], "MESSAGE_TOO_LONG")
        self.assertEqual(drafts_of(self.tg_id), 0)

    def test_empty_and_malformed(self):
        self.assertEqual(self.text("  \n ").json()["code"], "EMPTY_MESSAGE")
        self.assertEqual(vdaily.internal("POST", "/v1/internal/drafts", {"tg_id": self.tg_id}).status, 400)
        self.assertEqual(vdaily.internal("POST", "/v1/internal/drafts", {"text": "x"}).status, 400)

    def test_unknown_user(self):
        resp = self.text("потратил 500 на такси", tg_id=749999)
        self.assertEqual(resp.status, 404)
        self.assertEqual(resp.json()["code"], "USER_NOT_FOUND")

    def test_voice_intake_validation(self):
        self.assertNotIn(voice(self.tg_id).status, (400, 404, 422))
        self.assertEqual(voice(self.tg_id, with_file=False).status, 400)
        self.assertEqual(voice(749999).json()["code"], "USER_NOT_FOUND")
        self.assertEqual(vdaily.internal("POST", "/v1/internal/drafts/voice", {"tg_id": self.tg_id}).status, 400)


class RateLimitTest(unittest.TestCase):
    def test_drafts_per_user_per_minute(self):
        vdaily.start_user(740010)
        vdaily.start_user(740011)
        statuses = [vdaily.internal("POST", "/v1/internal/drafts", {"tg_id": 740010, "text": "x"}).status
                    for _ in range(25)]
        self.assertEqual(statuses.count(429), 5)  # DRAFTS_PER_MINUTE = 20
        other = vdaily.internal("POST", "/v1/internal/drafts", {"tg_id": 740011, "text": "x"})
        self.assertNotEqual(other.status, 429)
        limited = vdaily.internal("POST", "/v1/internal/drafts", {"tg_id": 740010, "text": "x"})
        self.assertEqual(limited.json()["code"], "RATE_LIMITED")


class ErrorsAndHeadersTest(unittest.TestCase):
    def test_framework_errors_are_json(self):
        resp = vdaily.request("GET", "/v1/nope")
        self.assertEqual(resp.status, 404)
        self.assertEqual(resp.json()["code"], "NOT_FOUND")
        resp = vdaily.request("DELETE", "/v1/health")
        self.assertEqual(resp.status, 405)
        self.assertEqual(resp.json()["code"], "METHOD_NOT_ALLOWED")
        # Drogon answers 413 itself and closes the connection, before advices run.
        resp = vdaily.internal("POST", "/v1/internal/drafts", raw=b"x" * (3 * 1024 * 1024),
                               headers={"Content-Type": "application/json"})
        self.assertEqual(resp.status, 413)

    def test_headers(self):
        resp = vdaily.request("GET", "/v1/health")
        self.assertEqual(resp.headers.get("Cache-Control"), "no-store")
        self.assertIsNone(resp.headers.get("Server"))

    def test_oversized_init_data_is_401(self):
        resp = vdaily.request("GET", "/v1/app/me", headers={"Authorization": "tma " + "a" * 9000})
        self.assertEqual(resp.status, 401)


class PurgeTest(unittest.TestCase):
    def test_expired_undecided_drafts_are_deleted(self):
        vdaily.start_user(740020, "Europe/Moscow")
        item = [("task", {"text": "x"})]
        stale, _ = vdaily.seed_draft(740020, item, expired=True, expired_minutes=120)
        late, _ = vdaily.seed_draft(740020, item, expired=True, expired_minutes=5)
        saved, _ = vdaily.seed_draft(740020, item, status="saved", expired=True, expired_minutes=120)
        fresh, _ = vdaily.seed_draft(740020, item)
        deadline = time.time() + 15
        while time.time() < deadline and vdaily.psql(f"SELECT count(*) FROM drafts WHERE id = '{stale}'") != "0":
            time.sleep(0.5)
        remaining = vdaily.psql(f"SELECT string_agg(id::text, ',') FROM drafts WHERE id IN "
                                f"('{stale}', '{late}', '{saved}', '{fresh}')").split(",")
        self.assertNotIn(stale, remaining)
        self.assertEqual(sorted(remaining), sorted([late, saved, fresh]))


if __name__ == "__main__":
    unittest.main()
