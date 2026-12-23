"""Product analytics events (FR-24) and the metrics computed from them
(scripts/metrics.sql)."""

import os
import unittest

import vdaily
from test_extraction import today
from test_review import finance, note, post


def events(tg_id):
    """{kind: count} of the user's events."""
    rows = vdaily.psql(f"SELECT a.kind, count(*) FROM analytics_events a JOIN users u ON u.id = a.user_id "
                       f"WHERE u.tg_id = {tg_id} GROUP BY a.kind")
    return {kind: int(n) for kind, n in (row.split("\t") for row in rows.splitlines())}


def metrics():
    """{"M-01": (value, sample), ...} as scripts/metrics.sql prints them."""
    with open(os.path.join(os.environ["VDAILY_ROOT"], "scripts", "metrics.sql"), encoding="utf-8") as f:
        rows = [row.split("\t") for row in vdaily.psql(f.read()).splitlines()]
    return {row[0]: (row[3], int(row[4])) for row in rows}


class AnalyticsTest(unittest.TestCase):
    next_tg_id = 790000

    def setUp(self):
        AnalyticsTest.next_tg_id += 10
        self.tg_id = AnalyticsTest.next_tg_id

    def draft(self, *items, status=201):
        resp = vdaily.text_draft(self.tg_id, vdaily.llm_answer(*items))
        self.assertEqual(resp.status, status, resp.body)
        return resp.json()

    def test_fr24_two_entries_one_edited_both_saved(self):
        # Only this user counts below; their first week is over.
        vdaily.psql("DELETE FROM analytics_events")
        vdaily.start_user(self.tg_id, "Asia/Novosibirsk")
        draft = self.draft(finance(550), note("Хороший день"))
        resp = vdaily.internal("PATCH", f"/v1/internal/drafts/{draft['id']}/items/{draft['items'][0]['id']}",
                               {"tg_id": self.tg_id, "fields": {"amount_minor": 50000}})
        self.assertEqual(resp.status, 200, resp.body)
        for _ in range(2):  # FR-12: a second tap adds no events either
            self.assertEqual(post(f"/v1/internal/drafts/{draft['id']}/confirm", self.tg_id).status, 200)
        self.assertEqual(events(self.tg_id), {"first_contact": 1, "item_proposed": 2, "item_edited": 1,
                                              "item_confirmed": 2, "item_saved": 2})
        saved = vdaily.psql("SELECT a.category, a.source, a.local_date, e.id = a.entry_id FROM analytics_events a "
                            "JOIN entries e ON e.draft_item_id = a.draft_item_id WHERE a.kind = 'item_saved' "
                            "ORDER BY a.category")
        day = today("Asia/Novosibirsk")
        self.assertEqual(saved.splitlines(), [f"finance\ttext\t{day}\tt", f"journal\ttext\t{day}\tt"])

        vdaily.psql("UPDATE analytics_events SET occurred_at = occurred_at - interval '8 days'")
        self.assertEqual(metrics(), {"M-01": ("100.0", 1), "M-02": ("1.0", 1), "M-03": ("50.0", 2), "M-04": ("0.0", 2)})
        # A confirmed entry that is not there is what M-04 is for.
        vdaily.psql(f"DELETE FROM entries WHERE draft_item_id = '{draft['items'][1]['id']}'")
        self.assertEqual(metrics()["M-04"], ("50.0", 2))

    def test_cancelled_draft(self):
        vdaily.start_user(self.tg_id)
        draft = self.draft(finance(500), note("Хороший день"))
        self.assertEqual(post(f"/v1/internal/drafts/{draft['id']}/cancel", self.tg_id).status, 200)
        self.assertEqual(events(self.tg_id), {"first_contact": 1, "item_proposed": 2, "item_cancelled": 2})

    def test_a_correction_changes_one_entry_and_drops_the_other(self):
        vdaily.start_user(self.tg_id)
        draft = self.draft(finance(550), note("Хороший день"))
        post(f"/v1/internal/drafts/{draft['id']}/correct", self.tg_id)
        self.draft(finance(500), status=200)
        self.assertEqual(events(self.tg_id), {"first_contact": 1, "item_proposed": 2, "item_edited": 1,
                                              "item_cancelled": 1})

    def test_an_answer_is_not_an_edit(self):
        vdaily.start_user(self.tg_id)
        self.draft(finance(None, question="Сколько потратили на такси?"))
        self.draft(finance(350), status=200)
        self.assertEqual(events(self.tg_id), {"first_contact": 1, "item_proposed": 1})

    def test_a_refused_confirm_is_not_a_confirmation(self):
        vdaily.start_user(self.tg_id)  # no timezone: an event cannot be saved yet (FR-25)
        draft = self.draft(("calendar", {"title": "Встреча", "date": today(days=1), "time": "15:00",
                                         "description": None, "remind_before_minutes": None}))
        self.assertEqual(post(f"/v1/internal/drafts/{draft['id']}/confirm", self.tg_id).status, 409)
        self.assertEqual(events(self.tg_id), {"first_contact": 1, "item_proposed": 1})

    def test_failed_messages(self):
        vdaily.start_user(self.tg_id)
        self.assertEqual(vdaily.text_draft(self.tg_id, "LLM:FAIL").status, 502)
        self.assertEqual(vdaily.voice(self.tg_id, b"FAIL").status, 502)
        self.assertEqual(vdaily.voice(self.tg_id, b"EMPTY").status, 422)
        self.assertEqual(events(self.tg_id), {"first_contact": 1, "draft_failed": 3})
        self.assertEqual(vdaily.psql(f"SELECT string_agg(a.source, ',' ORDER BY a.id) FROM analytics_events a "
                                     f"JOIN users u ON u.id = a.user_id WHERE u.tg_id = {self.tg_id} "
                                     f"AND a.kind = 'draft_failed'"), "text,voice,voice")


if __name__ == "__main__":
    unittest.main()
