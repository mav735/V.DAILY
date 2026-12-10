"""Both API surfaces reject callers without valid credentials (NFR-08, NFR-09)."""

import time
import unittest

import vdaily


class InternalAuthTest(unittest.TestCase):
    def test_missing_or_wrong_token_is_401(self):
        for token in ("", "wrong", vdaily.INTERNAL_SECRET + "x"):
            resp = vdaily.internal("POST", "/v1/internal/users/start", {"tg_id": 1}, token=token)
            self.assertEqual(resp.status, 401, repr(token))
            self.assertEqual(resp.json()["code"], "UNAUTHORIZED")

    def test_valid_token_passes_the_filter(self):
        resp = vdaily.internal("GET", "/v1/internal/reminders/due")
        self.assertNotIn(resp.status, (401, 503))


class MiniAppAuthTest(unittest.TestCase):
    def test_missing_header_is_401(self):
        resp = vdaily.request("GET", "/v1/app/me")
        self.assertEqual(resp.status, 401)
        self.assertEqual(resp.json()["code"], "UNAUTHORIZED")

    def test_tampered_init_data_is_401(self):
        data = vdaily.init_data(4242, tamper=True)
        resp = vdaily.request("GET", "/v1/app/me", headers={"Authorization": "tma " + data})
        self.assertEqual(resp.status, 401)

    def test_foreign_bot_token_is_401(self):
        data = vdaily.init_data(4242, token="999:other-bot")
        resp = vdaily.request("GET", "/v1/app/me", headers={"Authorization": "tma " + data})
        self.assertEqual(resp.status, 401)

    def test_expired_init_data_is_401(self):
        data = vdaily.init_data(4242, auth_date=int(time.time()) - 2 * 24 * 3600)
        resp = vdaily.request("GET", "/v1/app/me", headers={"Authorization": "tma " + data})
        self.assertEqual(resp.status, 401)
        self.assertEqual(resp.json()["code"], "INIT_DATA_EXPIRED")

    def test_valid_init_data_passes_the_filter(self):
        resp = vdaily.app("GET", "/v1/app/me", 4242)
        self.assertNotIn(resp.status, (401, 503))

    def test_cors_preflight_only_for_allowed_origin(self):
        ok = vdaily.request("OPTIONS", "/v1/app/me", headers={
            "Origin": "https://miniapp.test", "Access-Control-Request-Method": "GET"})
        self.assertEqual(ok.status, 204)
        self.assertEqual(ok.headers.get("Access-Control-Allow-Origin"), "https://miniapp.test")
        bad = vdaily.request("OPTIONS", "/v1/app/me", headers={
            "Origin": "https://evil.test", "Access-Control-Request-Method": "GET"})
        self.assertIsNone(bad.headers.get("Access-Control-Allow-Origin"))


if __name__ == "__main__":
    unittest.main()
