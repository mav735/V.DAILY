"""The tgbot end to end: fake Telegram -> tgbot -> backend -> PostgreSQL.
FR-01 start, FR-20 Mini App button, FR-25 timezone, FR-02/FR-03 input,
FR-06..FR-10 the draft card and its buttons."""

import time
import unittest

import vdaily
from test_extraction import today


def setUpModule():
    # The bot sets its commands and menu button once at startup; wait for that
    # so those calls do not mix into the first test.
    deadline = time.time() + 30
    while time.time() < deadline:
        if any(c["method"] == "setChatMenuButton" for c in vdaily.FakeTelegram.calls_since(0)):
            return
        time.sleep(0.2)
    raise AssertionError("tgbot never called setChatMenuButton")


def by_method(calls, method):
    return [c["params"] for c in calls if c["method"] == method]


def callback(tg_id, data, message_id=55, cb_id="cb"):
    return {"callback_query": {"id": cb_id, "data": data, "from": {"id": tg_id},
                               "message": {"message_id": message_id, "chat": {"id": tg_id, "type": "private"}}}}


def buttons(params):
    return [b["callback_data"] for row in params.get("reply_markup", {}).get("inline_keyboard", []) for b in row]


def entries_of(tg_id):
    return vdaily.psql(f"SELECT count(*) FROM entries e JOIN users u ON u.id = e.user_id WHERE u.tg_id = {tg_id}")


def progress_id(calls):
    """message_id the fake gave the bot's first sendMessage among `calls`."""
    return next(c["result"]["message_id"] for c in calls if c["method"] == "sendMessage")


class BotTest(unittest.TestCase):
    def setUp(self):
        self.tg = vdaily.FakeTelegram()

    def test_start_registers_user_greets_and_asks_timezone(self):
        tg_id = 710001
        self.tg.push(vdaily.message(tg_id, "/start"))
        sent = by_method(self.tg.wait_calls(2), "sendMessage")
        self.assertEqual(len(sent), 2)
        self.assertTrue(sent[0]["text"].startswith("Привет, Тест!"))
        button = sent[0]["reply_markup"]["inline_keyboard"][0][0]
        self.assertEqual(button["text"], "Открыть V.DAILY")
        self.assertEqual(button["web_app"]["url"], "https://miniapp.test")
        zones = [b["callback_data"] for row in sent[1]["reply_markup"]["inline_keyboard"] for b in row]
        self.assertIn("tz:Europe/Moscow", zones)
        self.assertEqual(vdaily.psql(f"SELECT count(*) FROM users WHERE tg_id = {tg_id}"), "1")

    def test_timezone_button_saves_zone(self):
        tg_id = 710002
        self.tg.push(vdaily.message(tg_id, "/start"))
        self.tg.wait_calls(2)
        self.tg.push({"callback_query": {
            "id": "cb-1", "data": "tz:Asia/Novosibirsk", "from": {"id": tg_id},
            "message": {"message_id": 55, "chat": {"id": tg_id, "type": "private"}}}})
        calls = self.tg.wait_calls(2)
        self.assertEqual(by_method(calls, "answerCallbackQuery")[0]["callback_query_id"], "cb-1")
        edit = by_method(calls, "editMessageText")[0]
        self.assertEqual(edit["message_id"], 55)
        self.assertIn("Новосибирск", edit["text"])
        self.assertEqual(vdaily.psql(f"SELECT timezone FROM users WHERE tg_id = {tg_id}"), "Asia/Novosibirsk")

    def test_text_is_answered_in_place_of_the_progress_note(self):
        tg_id = 710003
        self.tg.push(vdaily.message(tg_id, "Потратил 500 на такси"))
        calls = self.tg.wait_calls(2)
        progress = by_method(calls, "sendMessage")[0]
        self.assertEqual(progress["text"], "Обрабатываю…")
        final = by_method(calls, "editMessageText")
        self.assertEqual(len(final), 1)
        self.assertEqual(final[0]["message_id"], progress_id(calls))
        # fake_llm.py makes any message a note; the bot lists it (FR-06).
        self.assertIn("Вот что я нашёл:\n• Дневник: Потратил 500 на такси", final[0]["text"])
        # Unknown to the backend: the bot registered the user and retried.
        self.assertEqual(vdaily.psql(f"SELECT count(*) FROM users WHERE tg_id = {tg_id}"), "1")

    def test_too_long_text_explains_the_limit(self):
        # FR-27: 1001 characters are refused with the limit named.
        self.tg.push(vdaily.message(710007, "я" * 1001))
        final = by_method(self.tg.wait_calls(2), "editMessageText")
        self.assertIn("1000", final[0]["text"])
        self.assertEqual(vdaily.psql("SELECT count(*) FROM drafts d JOIN users u ON u.id = d.user_id "
                                     "WHERE u.tg_id = 710007"), "0")

    def test_voice_is_downloaded_and_answered(self):
        tg_id = 710004
        self.tg.push(vdaily.message(tg_id, voice={"file_id": "VOICE1", "duration": 3, "file_size": 2048}))
        calls = self.tg.wait_calls(4)
        methods = [c["method"] for c in calls]
        self.assertIn("getFile", methods)
        self.assertIn("download", methods)
        edits = by_method(calls, "editMessageText")
        self.assertEqual(len(edits), 1)
        # fake_stt.py answers its default phrase for the fake download.
        self.assertTrue(edits[0]["text"].startswith("Распознал: «Тестовое голосовое сообщение.»"))
        self.assertIn("• Дневник: Тестовое голосовое сообщение.", edits[0]["text"])

    def card(self, tg_id, text):
        """Send `text`, return the card the bot put in place of the progress note."""
        self.tg.push(vdaily.message(tg_id, text))
        card = by_method(self.tg.wait_calls(2), "editMessageText")[0]
        return card, card["text"], buttons(card)

    def test_fr08_save_button_stores_the_entries(self):
        tg_id = 710011
        _, text, data = self.card(tg_id, vdaily.llm_answer(
            ("finance", {"amount_rub": 500, "expense_category": "transport", "date": today(), "description": "Такси"})))
        self.assertIn("• Финансы: 500 ₽ Такси", text)
        self.assertEqual([d[:4] for d in data], ["d:s:", "d:e:", "d:c:"])
        self.assertEqual(entries_of(tg_id), "0")  # nothing before the tap (FR-08)

        self.tg.push(callback(tg_id, data[0]))
        calls = self.tg.wait_calls(2)
        self.assertEqual(by_method(calls, "answerCallbackQuery")[0]["text"], "Сохранено")
        edit = by_method(calls, "editMessageText")[0]
        self.assertEqual(edit["message_id"], 55)
        self.assertTrue(edit["text"].startswith("Сохранил:\n• Финансы: 500 ₽ Такси"), edit["text"])
        self.assertEqual(entries_of(tg_id), "1")

        # FR-12: a second tap saves nothing new.
        self.tg.push(callback(tg_id, data[0], cb_id="cb2"))
        self.tg.wait_calls(2)
        self.assertEqual(entries_of(tg_id), "1")

    def test_fr07_edit_button_then_a_correction(self):
        tg_id = 710012
        _, _, data = self.card(tg_id, vdaily.llm_answer(
            ("finance", {"amount_rub": 550, "expense_category": "transport", "date": today(), "description": "Такси"})))
        self.tg.push(callback(tg_id, data[1]))
        edit = by_method(self.tg.wait_calls(2), "editMessageText")[0]
        self.assertIn("что поправить", edit["text"])
        self.assertEqual([d[:4] for d in buttons(edit)], ["d:s:", "d:c:"])

        _, text, new_data = self.card(tg_id, vdaily.llm_answer(
            ("finance", {"amount_rub": 500, "expense_category": "transport", "date": today(), "description": "Такси"})))
        self.assertTrue(text.startswith("Обновил записи:\n• Финансы: 500 ₽ Такси"), text)
        self.assertEqual(new_data, data)  # the same draft
        self.tg.push(callback(tg_id, new_data[0]))
        self.tg.wait_calls(2)
        self.assertEqual(vdaily.psql(f"SELECT x.amount_minor FROM expenses x JOIN entries e ON e.id = x.entry_id "
                                     f"JOIN users u ON u.id = e.user_id WHERE u.tg_id = {tg_id}"), "50000")

    def test_fr10_question_then_answer(self):
        tg_id = 710013
        _, text, data = self.card(tg_id, vdaily.llm_answer(
            ("finance", {"amount_rub": None, "expense_category": "transport", "date": today(), "description": "Такси"},
             "Сколько стоило такси?")))
        self.assertTrue(text.endswith("\n\nСколько стоило такси?"), text)
        self.assertEqual([d[:4] for d in data], ["d:c:"])  # only cancel until answered

        _, text, data = self.card(tg_id, vdaily.llm_answer(
            ("finance", {"amount_rub": 300, "expense_category": "transport", "date": today(), "description": "Такси"})))
        self.assertIn("• Финансы: 300 ₽ Такси", text)
        self.assertEqual([d[:4] for d in data], ["d:s:", "d:e:", "d:c:"])

    def test_fr09_cancel_button(self):
        tg_id = 710014
        _, _, data = self.card(tg_id, "Хороший день")
        self.tg.push(callback(tg_id, data[2]))
        edit = by_method(self.tg.wait_calls(2), "editMessageText")[0]
        self.assertEqual(edit["text"], "Отменил — ничего не сохранил.")
        self.assertNotIn("reply_markup", edit)
        self.assertEqual(vdaily.psql(f"SELECT d.status FROM drafts d JOIN users u ON u.id = d.user_id "
                                     f"WHERE u.tg_id = {tg_id}"), "cancelled")

    def test_fr25_an_event_asks_the_zone_and_saves_on_that_tap(self):
        tg_id = 710015  # never chose a zone
        _, _, data = self.card(tg_id, vdaily.llm_answer(
            ("calendar", {"title": "Встреча", "date": "2027-01-15", "time": "15:00", "description": None,
                          "remind_before_minutes": None})))
        self.tg.push(callback(tg_id, data[0]))
        sent = by_method(self.tg.wait_calls(2), "sendMessage")[0]
        self.assertIn("часовой пояс", sent["text"])
        zones = buttons(sent)
        self.assertTrue(all(z.startswith("z:") and len(z) <= 64 for z in zones), zones)

        self.tg.push(callback(tg_id, zones[0], message_id=56))
        edit = by_method(self.tg.wait_calls(2), "editMessageText")[0]
        self.assertEqual(edit["message_id"], 56)
        self.assertIn("Сохранил:\n• Календарь: Встреча, 15.01.2027 15:00", edit["text"])
        self.assertEqual(entries_of(tg_id), "1")

    def test_photo_gets_a_hint(self):
        self.tg.push(vdaily.message(710005, photo=[{"file_id": "P1"}]))
        sent = by_method(self.tg.wait_calls(1), "sendMessage")
        self.assertIn("текст и голосовые", sent[0]["text"])

    def test_help_and_unknown_commands(self):
        self.tg.push(vdaily.message(710006, "/help"))
        self.tg.push(vdaily.message(710006, "/whatever"))
        sent = by_method(self.tg.wait_calls(2), "sendMessage")
        self.assertEqual(len(sent), 2)
        self.assertEqual(sent[0]["text"], sent[1]["text"])
        self.assertIn("/timezone", sent[0]["text"])


if __name__ == "__main__":
    unittest.main()
