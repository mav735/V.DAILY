"""Draft review before saving: read, edit (FR-07), confirm (FR-08, FR-11..FR-19),
idempotent confirm (FR-12), cancel (FR-09), ownership (NFR-08)."""

import threading
import unittest

import vdaily

PRD = [
    ("calendar", {"title": "Встреча с Андреем", "date": "2026-10-13", "time": "15:00", "remind_before_minutes": 60}),
    ("food", {"description": "борщ", "meal_type": "lunch", "date": "2026-10-12",
              "kcal": 250, "protein_g": 10, "fat_g": 9, "carbs_g": 30, "portion_assumed": True}),
    ("task", {"text": "Оплатить интернет"}),
    ("finance", {"amount_minor": 55000, "category": "transport", "description": "такси", "date": "2026-10-12"}),
]


def count(sql):
    return int(vdaily.psql(sql))


class DraftReviewTest(unittest.TestCase):
    tg_id = 720001

    @classmethod
    def setUpClass(cls):
        vdaily.start_user(cls.tg_id, "Europe/Moscow")

    def confirm(self, draft_id, tg_id=None):
        return vdaily.internal("POST", f"/v1/internal/drafts/{draft_id}/confirm", {"tg_id": tg_id or self.tg_id})

    def patch(self, draft_id, item_id, body, tg_id=None):
        body = dict(body, tg_id=tg_id or self.tg_id)
        return vdaily.internal("PATCH", f"/v1/internal/drafts/{draft_id}/items/{item_id}", body)

    def test_get_draft(self):
        draft_id, items = vdaily.seed_draft(self.tg_id, PRD)
        resp = vdaily.internal("GET", f"/v1/internal/drafts/{draft_id}?tg_id={self.tg_id}")
        self.assertEqual(resp.status, 200)
        draft = resp.json()
        self.assertEqual(draft["status"], "proposed")
        self.assertEqual([i["category"] for i in draft["items"]], ["calendar", "food", "task", "finance"])
        self.assertEqual(draft["items"][0]["id"], items[0])
        self.assertFalse(draft["items"][0]["edited"])

    def test_prd_scenario_edit_then_confirm_saves_four_entries(self):
        draft_id, items = vdaily.seed_draft(self.tg_id, PRD)
        self.assertEqual(count(f"SELECT count(*) FROM entries e JOIN draft_items i ON i.id = e.draft_item_id "
                               f"WHERE i.draft_id = '{draft_id}'"), 0)  # FR-08: nothing before confirm

        # FR-07: 550 -> 500 rubles.
        resp = self.patch(draft_id, items[3], {"fields": {"amount_minor": 50000}})
        self.assertEqual(resp.status, 200, resp.body)
        item = resp.json()["items"][3]
        self.assertEqual(item["fields"]["amount_minor"], 50000)
        self.assertTrue(item["edited"])

        resp = self.confirm(draft_id)
        self.assertEqual(resp.status, 200, resp.body)
        body = resp.json()
        self.assertEqual(body["status"], "saved")
        self.assertEqual(len(body["entry_ids"]), 4)

        self.assertEqual(vdaily.psql(f"SELECT amount_minor FROM expenses WHERE entry_id = '{body['entry_ids'][3]}'"), "50000")
        self.assertEqual(vdaily.psql(f"SELECT title || ' ' || event_time FROM calendar_events "
                                     f"WHERE entry_id = '{body['entry_ids'][0]}'"), "Встреча с Андреем 15:00:00")
        # FR-14: one hour before 15:00 Moscow = 11:00 UTC.
        self.assertEqual(vdaily.psql(f"SELECT to_char(remind_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI') FROM reminders "
                                     f"WHERE entry_id = '{body['entry_ids'][0]}'"), "2026-10-13 11:00")
        # FR-16: no invented due date.
        self.assertEqual(vdaily.psql(f"SELECT coalesce(entry_date::text, 'none') FROM entries "
                                     f"WHERE id = '{body['entry_ids'][2]}'"), "none")
        self.assertEqual(vdaily.psql(f"SELECT status FROM drafts WHERE id = '{draft_id}'"), "saved")

    def test_repeated_confirm_creates_no_duplicates(self):
        draft_id, _ = vdaily.seed_draft(self.tg_id, PRD[2:4])
        first = self.confirm(draft_id)
        second = self.confirm(draft_id)
        self.assertEqual(first.status, 200)
        self.assertEqual(second.status, 200)
        self.assertEqual(first.json()["entry_ids"], second.json()["entry_ids"])
        self.assertEqual(count(f"SELECT count(*) FROM entries e JOIN draft_items i ON i.id = e.draft_item_id "
                               f"WHERE i.draft_id = '{draft_id}'"), 2)

    def test_concurrent_confirms_save_once(self):
        draft_id, _ = vdaily.seed_draft(self.tg_id, PRD[:2])
        results = []
        threads = [threading.Thread(target=lambda: results.append(self.confirm(draft_id))) for _ in range(5)]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        self.assertEqual([r.status for r in results], [200] * 5)
        self.assertEqual(len({tuple(r.json()["entry_ids"]) for r in results}), 1)
        self.assertEqual(count(f"SELECT count(*) FROM entries e JOIN draft_items i ON i.id = e.draft_item_id "
                               f"WHERE i.draft_id = '{draft_id}'"), 2)

    def test_cancel_saves_nothing_and_is_final(self):
        draft_id, items = vdaily.seed_draft(self.tg_id, PRD[:2])
        resp = vdaily.internal("POST", f"/v1/internal/drafts/{draft_id}/cancel", {"tg_id": self.tg_id})
        self.assertEqual(resp.status, 200)
        self.assertEqual(resp.json()["status"], "cancelled")
        again = vdaily.internal("POST", f"/v1/internal/drafts/{draft_id}/cancel", {"tg_id": self.tg_id})
        self.assertEqual(again.status, 200)
        self.assertEqual(self.confirm(draft_id).status, 409)
        self.assertEqual(self.patch(draft_id, items[0], {"fields": {"title": "x"}}).status, 409)
        self.assertEqual(count(f"SELECT count(*) FROM entries e JOIN draft_items i ON i.id = e.draft_item_id "
                               f"WHERE i.draft_id = '{draft_id}'"), 0)

    def test_saved_draft_cannot_be_cancelled(self):
        draft_id, _ = vdaily.seed_draft(self.tg_id, PRD[2:3])
        self.confirm(draft_id)
        resp = vdaily.internal("POST", f"/v1/internal/drafts/{draft_id}/cancel", {"tg_id": self.tg_id})
        self.assertEqual(resp.status, 409)

    def test_missing_amount_blocks_confirm_until_filled(self):
        # FR-10: "Потратил на такси".
        draft_id, items = vdaily.seed_draft(self.tg_id, [
            ("finance", {"category": "transport", "description": "такси", "date": "2026-10-12"}, ["amount_minor"])])
        resp = self.confirm(draft_id)
        self.assertEqual(resp.status, 409)
        self.assertEqual(resp.json()["code"], "DRAFT_INCOMPLETE")
        self.assertIn("amount_minor", resp.json()["message"])
        resp = self.patch(draft_id, items[0], {"fields": {"amount_minor": 30000}})
        self.assertEqual(resp.json()["items"][0]["missing"], [])
        self.assertEqual(self.confirm(draft_id).status, 200)

    def test_change_category_keeps_main_text(self):
        draft_id, items = vdaily.seed_draft(self.tg_id, [("task", {"text": "идея для подарка", "due_date": "2026-10-20"})])
        resp = self.patch(draft_id, items[0], {"category": "journal"})
        self.assertEqual(resp.status, 200, resp.body)
        item = resp.json()["items"][0]
        self.assertEqual(item["category"], "journal")
        self.assertEqual(item["fields"], {"text": "идея для подарка"})
        resp = self.patch(draft_id, items[0], {"category": "calendar"})
        item = resp.json()["items"][0]
        self.assertEqual(item["fields"]["title"], "идея для подарка")
        self.assertIn("date", item["missing"])

    def test_invalid_edits_are_422(self):
        draft_id, items = vdaily.seed_draft(self.tg_id, PRD[3:4])
        for fields in ({"amount_minor": -5}, {"amount_minor": "500"}, {"date": "2026-13-01"},
                       {"category": "yachts"}, {"currency": "USD"}, {"colour": "red"}):
            resp = self.patch(draft_id, items[0], {"fields": fields})
            self.assertEqual(resp.status, 422, fields)
            self.assertEqual(resp.json()["code"], "INVALID_FIELDS")
        bad = self.patch(draft_id, items[0], {"category": "shopping"})
        self.assertEqual(bad.status, 400)
        nothing = self.patch(draft_id, items[0], {})
        self.assertEqual(nothing.status, 400)

    def test_expired_draft_cannot_be_confirmed(self):
        draft_id, _ = vdaily.seed_draft(self.tg_id, PRD[2:3], expired=True)
        resp = self.confirm(draft_id)
        self.assertEqual(resp.status, 409)
        self.assertEqual(resp.json()["code"], "DRAFT_EXPIRED")

    def test_calendar_needs_timezone(self):
        vdaily.start_user(720002)
        draft_id, _ = vdaily.seed_draft(720002, PRD[:1])
        resp = self.confirm(draft_id, tg_id=720002)
        self.assertEqual(resp.status, 409)
        self.assertEqual(resp.json()["code"], "TIMEZONE_REQUIRED")


class DraftOwnershipTest(unittest.TestCase):
    def test_other_user_cannot_touch_a_draft(self):
        vdaily.start_user(720010, "Europe/Moscow")
        vdaily.start_user(720011, "Europe/Moscow")
        draft_id, items = vdaily.seed_draft(720010, PRD[2:3])
        other = 720011
        self.assertEqual(vdaily.internal("GET", f"/v1/internal/drafts/{draft_id}?tg_id={other}").status, 404)
        self.assertEqual(vdaily.internal("POST", f"/v1/internal/drafts/{draft_id}/confirm", {"tg_id": other}).status, 404)
        self.assertEqual(vdaily.internal("POST", f"/v1/internal/drafts/{draft_id}/cancel", {"tg_id": other}).status, 404)
        resp = vdaily.internal("PATCH", f"/v1/internal/drafts/{draft_id}/items/{items[0]}",
                               {"tg_id": other, "fields": {"text": "взлом"}})
        self.assertEqual(resp.status, 404)
        self.assertEqual(vdaily.psql(f"SELECT status FROM drafts WHERE id = '{draft_id}'"), "proposed")

    def test_malformed_ids(self):
        self.assertEqual(vdaily.internal("GET", "/v1/internal/drafts/not-a-uuid?tg_id=1").status, 404)
        self.assertEqual(vdaily.internal("GET", "/v1/internal/drafts/00000000-0000-0000-0000-000000000000").status, 400)
        resp = vdaily.internal("POST", "/v1/internal/drafts/x'--/confirm", {"tg_id": 1})
        self.assertIn(resp.status, (400, 404))


if __name__ == "__main__":
    unittest.main()
