"""The tgbot end to end: fake Telegram -> tgbot -> backend -> PostgreSQL.
FR-01 start, FR-20 Mini App button, FR-25 timezone, FR-02/FR-03 input."""

import time
import unittest

import vdaily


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
