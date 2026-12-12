"""Mini App screens: Today (FR-21), Calendar (FR-22), Finance (FR-23), and
isolation between users (NFR-08)."""

import unittest

import vdaily

A, B = 730001, 730002


def save(tg_id, items):
    draft_id, _ = vdaily.seed_draft(tg_id, items)
    resp = vdaily.internal("POST", f"/v1/internal/drafts/{draft_id}/confirm", {"tg_id": tg_id})
    assert resp.status == 200, resp.body
    return resp.json()["entry_ids"]


class ViewsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        vdaily.start_user(A, "Europe/Moscow")
        vdaily.start_user(B, "Europe/Moscow")
        save(A, [
            ("calendar", {"title": "Встреча с Андреем", "date": "2026-10-13", "time": "15:00", "remind_before_minutes": 60}),
            ("calendar", {"title": "Созвон", "date": "2026-10-14", "time": "10:00"}),
            ("calendar", {"title": "День рождения", "date": "2026-10-14"}),
            ("task", {"text": "Оплатить интернет", "due_date": "2026-10-14", "due_time": "18:00"}),
            ("task", {"text": "Когда-нибудь"}),
            ("finance", {"amount_minor": 50000, "category": "transport", "description": "такси", "date": "2026-10-14"}),
            ("finance", {"amount_minor": 30000, "category": "food", "date": "2026-10-14"}),
            ("finance", {"amount_minor": 12000, "category": "transport", "date": "2026-10-01"}),
            ("food", {"description": "борщ", "meal_type": "lunch", "date": "2026-10-14",
                      "kcal": 250.5, "protein_g": 10, "fat_g": 9, "carbs_g": 30, "portion_assumed": True}),
            ("journal", {"text": "Секрет пользователя A", "related_date": "2026-10-14"}),
        ])

    def test_today_has_all_four_blocks(self):
        resp = vdaily.app("GET", "/v1/app/today?date=2026-10-14", A)
        self.assertEqual(resp.status, 200, resp.body)
        day = resp.json()
        self.assertEqual(day["date"], "2026-10-14")
        self.assertEqual([e["title"] for e in day["events"]], ["День рождения", "Созвон"])
        self.assertEqual([t["text"] for t in day["tasks"]], ["Оплатить интернет"])
        self.assertEqual(day["tasks"][0]["due_time"], "18:00")
        self.assertFalse(day["tasks"][0]["done"])
        self.assertEqual(sorted(e["amount_minor"] for e in day["expenses"]), [30000, 50000])
        self.assertEqual(day["meals"][0]["description"], "борщ")
        self.assertEqual(day["meals"][0]["kcal"], 250.5)
        self.assertTrue(day["meals"][0]["portion_assumed"])

    def test_today_defaults_to_local_date(self):
        resp = vdaily.app("GET", "/v1/app/today", A)
        self.assertEqual(resp.status, 200)
        local = vdaily.psql("SELECT (now() AT TIME ZONE 'Europe/Moscow')::date")
        self.assertEqual(resp.json()["date"], local)

    def test_calendar_by_date(self):
        # FR-22: picking the 14th shows the 14th only.
        resp = vdaily.app("GET", "/v1/app/calendar?from=2026-10-14&to=2026-10-14", A)
        self.assertEqual(resp.status, 200)
        self.assertNotIn("Встреча с Андреем", [e["title"] for e in resp.json()["items"]])
        week = vdaily.app("GET", "/v1/app/calendar?from=2026-10-12&to=2026-10-18", A).json()["items"]
        self.assertEqual([e["date"] for e in week], ["2026-10-13", "2026-10-14", "2026-10-14"])
        self.assertEqual(week[0]["remind_before_minutes"], 60)
        self.assertIsNone(week[1]["remind_before_minutes"])

    def test_expenses_with_totals(self):
        resp = vdaily.app("GET", "/v1/app/expenses?from=2026-10-01&to=2026-10-31", A)
        self.assertEqual(resp.status, 200)
        body = resp.json()
        self.assertEqual(len(body["items"]), 3)
        self.assertEqual(body["items"][0]["date"], "2026-10-14")
        self.assertEqual(body["totals"], [{"category": "transport", "amount_minor": 62000},
                                          {"category": "food", "amount_minor": 30000}])
        self.assertTrue(all(i["currency"] == "RUB" for i in body["items"]))

    def test_bad_ranges(self):
        for query in ("from=2026-10-14&to=2026-10-13", "from=2026-10-01&to=2026-12-31", "from=2026-10-01",
                      "from=14.10.2026&to=2026-10-14", ""):
            for path in ("/v1/app/calendar", "/v1/app/expenses"):
                resp = vdaily.app("GET", f"{path}?{query}", A)
                self.assertEqual(resp.status, 400, (path, query))
                self.assertEqual(resp.json()["code"], "BAD_RANGE")
        self.assertEqual(vdaily.app("GET", "/v1/app/today?date=yesterday", A).status, 400)

    def test_other_user_sees_nothing(self):
        # NFR-08: B with A's dates sees no entries of A.
        day = vdaily.app("GET", "/v1/app/today?date=2026-10-14", B).json()
        self.assertEqual((day["events"], day["tasks"], day["expenses"], day["meals"]), ([], [], [], []))
        self.assertEqual(vdaily.app("GET", "/v1/app/calendar?from=2026-10-01&to=2026-10-31", B).json()["items"], [])
        expenses = vdaily.app("GET", "/v1/app/expenses?from=2026-10-01&to=2026-10-31", B).json()
        self.assertEqual((expenses["items"], expenses["totals"]), ([], []))

    def test_unknown_user_is_404(self):
        self.assertEqual(vdaily.app("GET", "/v1/app/today", 730099).status, 404)


if __name__ == "__main__":
    unittest.main()
