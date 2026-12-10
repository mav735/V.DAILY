"""Users: /start from the bot (FR-01, FR-24), timezone (FR-25), Mini App profile (FR-20)."""

import unittest

import vdaily


class StartTest(unittest.TestCase):
    def test_first_start_creates_user_and_records_first_contact_once(self):
        tg_id = 700001
        first = vdaily.internal("POST", "/v1/internal/users/start",
                                {"tg_id": tg_id, "username": "anya", "first_name": "Аня", "language_code": "ru"})
        self.assertEqual(first.status, 201)
        user = first.json()
        self.assertEqual(user["tg_id"], tg_id)
        self.assertEqual(user["first_name"], "Аня")
        self.assertIsNone(user["timezone"])
        self.assertRegex(user["created_at"], r"^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ$")

        again = vdaily.internal("POST", "/v1/internal/users/start", {"tg_id": tg_id, "first_name": "Анна"})
        self.assertEqual(again.status, 200)
        self.assertEqual(again.json()["id"], user["id"])
        self.assertEqual(again.json()["first_name"], "Анна")

        events = vdaily.psql(
            f"SELECT count(*) FROM analytics_events e JOIN users u ON u.id = e.user_id "
            f"WHERE u.tg_id = {tg_id} AND e.kind = 'first_contact'")
        self.assertEqual(events, "1")

    def test_bad_bodies_are_400(self):
        for body in ({}, {"tg_id": 0}, {"tg_id": -5}, {"tg_id": "12"}, {"tg_id": 1.5},
                     {"tg_id": 12, "first_name": 7}):
            resp = vdaily.internal("POST", "/v1/internal/users/start", body)
            self.assertEqual(resp.status, 400, body)
            self.assertEqual(resp.json()["code"], "BAD_REQUEST")
        resp = vdaily.internal("POST", "/v1/internal/users/start", raw=b"not json",
                               headers={"Content-Type": "application/json"})
        self.assertEqual(resp.status, 400)


class TimezoneTest(unittest.TestCase):
    tg_id = 700002

    @classmethod
    def setUpClass(cls):
        vdaily.internal("POST", "/v1/internal/users/start", {"tg_id": cls.tg_id})

    def put(self, tz, tg_id=None):
        return vdaily.internal("PUT", f"/v1/internal/users/{tg_id or self.tg_id}/timezone", {"timezone": tz})

    def test_known_zone_is_saved(self):
        resp = self.put("Asia/Yekaterinburg")
        self.assertEqual(resp.status, 200)
        self.assertEqual(resp.json()["timezone"], "Asia/Yekaterinburg")
        self.assertEqual(vdaily.psql(f"SELECT timezone FROM users WHERE tg_id = {self.tg_id}"), "Asia/Yekaterinburg")

    def test_unknown_or_odd_zone_is_400(self):
        for tz in ("Mars/Olympus", "MSK+1", "posix/Europe/Moscow", "", "Europe//Moscow", "../etc/passwd"):
            resp = self.put(tz)
            self.assertEqual(resp.status, 400, tz)
            self.assertEqual(resp.json()["code"], "INVALID_TIMEZONE", tz)

    def test_unknown_user_is_404(self):
        resp = self.put("Europe/Moscow", tg_id=799999)
        self.assertEqual(resp.status, 404)
        self.assertEqual(resp.json()["code"], "USER_NOT_FOUND")


class MiniAppMeTest(unittest.TestCase):
    def test_me_returns_only_the_signed_user(self):
        vdaily.internal("POST", "/v1/internal/users/start", {"tg_id": 700003, "first_name": "Миша"})
        resp = vdaily.app("GET", "/v1/app/me", 700003)
        self.assertEqual(resp.status, 200)
        self.assertEqual(resp.json()["tg_id"], 700003)
        self.assertEqual(resp.json()["first_name"], "Миша")

    def test_me_before_start_is_404(self):
        resp = vdaily.app("GET", "/v1/app/me", 700004)
        self.assertEqual(resp.status, 404)
        self.assertEqual(resp.json()["code"], "USER_NOT_FOUND")

    def test_set_timezone_from_mini_app(self):
        vdaily.internal("POST", "/v1/internal/users/start", {"tg_id": 700005})
        resp = vdaily.app("PUT", "/v1/app/me/timezone", 700005, {"timezone": "Europe/Moscow"})
        self.assertEqual(resp.status, 200)
        self.assertEqual(resp.json()["timezone"], "Europe/Moscow")
        bad = vdaily.app("PUT", "/v1/app/me/timezone", 700005, {"timezone": "Nowhere/Land"})
        self.assertEqual(bad.status, 400)


if __name__ == "__main__":
    unittest.main()
