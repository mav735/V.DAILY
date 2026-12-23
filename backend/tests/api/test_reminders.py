"""Reminders (FR-14): the queue in PostgreSQL behind /v1/internal/reminders,
and the bot that drains it."""

import datetime as dt
import time
import unittest
import uuid
import zoneinfo

import vdaily
from test_bot import buttons, by_method, callback


def event(title, minutes_ahead, remind, zone="Europe/Moscow"):
    """A calendar item `minutes_ahead` from this minute, in the user's zone."""
    when = dt.datetime.now(zoneinfo.ZoneInfo(zone)) + dt.timedelta(minutes=minutes_ahead)
    fields = {"title": title, "date": when.strftime("%Y-%m-%d"), "time": when.strftime("%H:%M")}
    if remind is not None:
        fields["remind_before_minutes"] = remind
    return ("calendar", fields)


def due(query=""):
    resp = vdaily.internal("GET", "/v1/internal/reminders/due" + query)
    assert resp.status == 200, resp.body
    return resp.json()["items"]


def sent(reminder_id):
    return vdaily.internal("POST", f"/v1/internal/reminders/{reminder_id}/sent")


class ReminderQueueTest(unittest.TestCase):
    """The backend's side; the bot is paused so that it does not take the
    reminders first."""

    tg_id = 720001

    @classmethod
    def setUpClass(cls):
        vdaily.compose("pause", "tgbot")
        cls.addClassCleanup(vdaily.compose, "unpause", "tgbot")
        vdaily.start_user(cls.tg_id, "Europe/Moscow")

    def setUp(self):
        vdaily.psql("DELETE FROM reminders")

    def save(self, *items, tg_id=None):
        tg_id = tg_id or self.tg_id
        draft_id, _ = vdaily.seed_draft(tg_id, list(items))
        resp = vdaily.internal("POST", f"/v1/internal/drafts/{draft_id}/confirm", {"tg_id": tg_id})
        self.assertEqual(resp.status, 200, resp.body)

    def status(self):
        return vdaily.psql("SELECT string_agg(status || ' ' || attempts, ',' ORDER BY remind_at) FROM reminders")

    def claimed_ago(self, seconds):
        vdaily.psql(f"UPDATE reminders SET claimed_at = now() - interval '{seconds} seconds'")

    def test_due_reminder_has_what_the_message_needs(self):
        # "Напомни за час" about an event in an hour, in the user's own zone (FR-25).
        tg_id, zone = 720002, "Asia/Novosibirsk"
        vdaily.start_user(tg_id, zone)
        item = event("Встреча с Андреем", 60, 60, zone)
        self.save(item, tg_id=tg_id)
        items = due()
        self.assertEqual(len(items), 1)
        got = items[0]
        remind_at = dt.datetime.strptime(got.pop("remind_at"), "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=dt.timezone.utc)
        self.assertLess(abs((dt.datetime.now(dt.timezone.utc) - remind_at).total_seconds()), 120)
        uuid.UUID(got.pop("id"))
        today = dt.datetime.now(zoneinfo.ZoneInfo(zone)).date()
        days = (dt.date.fromisoformat(item[1]["date"]) - today).days
        self.assertEqual(got, {"tg_id": tg_id, "title": "Встреча с Андреем", "event_date": item[1]["date"],
                               "event_time": item[1]["time"], "days_until": days})

    def test_only_what_was_asked_and_only_in_time(self):
        self.save(event("Без напоминания", 0, None), event("Ещё рано", 180, 60))
        self.assertEqual(due(), [])
        self.assertEqual(self.status(), "pending 0")

    def test_a_reminder_is_handed_out_once_and_acknowledged(self):
        self.save(event("Встреча", 60, 60))
        reminder_id = due()[0]["id"]
        self.assertEqual(due(), [])
        self.assertEqual(self.status(), "claimed 1")
        self.assertEqual(sent(reminder_id).status, 204)
        self.assertEqual(sent(reminder_id).status, 204)  # a repeated acknowledgement is fine
        self.assertEqual(self.status(), "sent 1")
        self.claimed_ago(24 * 3600)
        self.assertEqual(due(), [])

    def test_unknown_reminder_is_404(self):
        for reminder_id in (uuid.uuid4(), "not-a-uuid"):
            resp = sent(reminder_id)
            self.assertEqual(resp.status, 404, reminder_id)
            self.assertEqual(resp.json()["code"], "REMINDER_NOT_FOUND")

    def test_unacknowledged_reminder_comes_back_later_and_later(self):
        self.save(event("Встреча", 60, 60))
        reminder_id = due()[0]["id"]
        self.claimed_ago(50)
        self.assertEqual(due(), [])
        self.claimed_ago(61)
        self.assertEqual([r["id"] for r in due()], [reminder_id])
        self.claimed_ago(61)  # the second pause is two minutes
        self.assertEqual(due(), [])
        self.claimed_ago(121)
        self.assertEqual([r["id"] for r in due()], [reminder_id])
        self.assertEqual(self.status(), "claimed 3")

    def test_gives_up_after_ten_attempts(self):
        self.save(event("Встреча", 60, 60))
        due()
        vdaily.psql("UPDATE reminders SET attempts = 10, claimed_at = now() - interval '2 hours'")
        self.assertEqual(due(), [])
        self.assertEqual(self.status(), "failed 10")

    def test_event_that_already_began_is_not_announced(self):
        self.save(event("Только что", -5, 0), event("Давно началась", -20, 0))
        self.assertEqual([r["title"] for r in due()], ["Только что"])
        self.assertEqual(self.status(), "failed 0,claimed 1")

    def test_limit_takes_the_earliest_first(self):
        self.save(event("Третье", 58, 60), event("Первое", 56, 60), event("Второе", 57, 60))
        self.assertEqual([r["title"] for r in due("?limit=2")], ["Первое", "Второе"])
        self.assertEqual([r["title"] for r in due("?limit=2")], ["Третье"])
        for limit in ("0", "101", "abc", "-1"):
            resp = vdaily.internal("GET", f"/v1/internal/reminders/due?limit={limit}")
            self.assertEqual(resp.status, 400, limit)


class ReminderBotTest(unittest.TestCase):
    def test_fr14_from_the_message_to_the_reminder(self):
        tg_id = 720101
        vdaily.start_user(tg_id, "Europe/Moscow")
        tg = vdaily.FakeTelegram()
        fields = dict(event("Встреча с Андреем", 60, 60)[1], description=None)
        tg.push(vdaily.message(tg_id, vdaily.llm_answer(("calendar", fields))))
        card = by_method(tg.wait_calls(2), "editMessageText")[0]
        self.assertIn(f"{fields['time']}, напомню за 1 ч", card["text"])

        tg.push(callback(tg_id, buttons(card)[0]))
        calls = tg.wait_calls(3)
        messages = by_method(calls, "sendMessage")
        self.assertEqual(len(messages), 1, calls)
        self.assertEqual(messages[0]["chat_id"], tg_id)
        self.assertRegex(messages[0]["text"],
                         rf"^Напоминаю: Встреча с Андреем\n(Сегодня|Завтра) в {fields['time']}$")

        time.sleep(3)  # several polls later
        self.assertEqual(tg.wait_calls(0), [])
        self.assertEqual(vdaily.psql(f"SELECT r.status FROM reminders r JOIN entries e ON e.id = r.entry_id "
                                     f"JOIN users u ON u.id = e.user_id WHERE u.tg_id = {tg_id}"), "sent")


if __name__ == "__main__":
    unittest.main()
