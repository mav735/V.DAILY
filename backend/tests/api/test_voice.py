"""Voice messages (I04, FR-03, FR-26, FR-27) against fake_stt.py and fake_llm.py."""

import unittest

import vdaily


def drafts_of(tg_id):
    return int(vdaily.psql(f"SELECT count(*) FROM drafts d JOIN users u ON u.id = d.user_id WHERE u.tg_id = {tg_id}"))


class VoiceTest(unittest.TestCase):
    tg_id = 750001

    @classmethod
    def setUpClass(cls):
        vdaily.start_user(cls.tg_id, "Europe/Moscow")

    def test_transcript_becomes_a_proposed_draft(self):
        resp = vdaily.voice(self.tg_id, "TEXT:Потратил 500 рублей на такси.".encode())
        self.assertEqual(resp.status, 201)
        draft = resp.json()
        self.assertEqual((draft["status"], draft["source"]), ("proposed", "voice"))
        self.assertEqual(draft["transcript"], "Потратил 500 рублей на такси.")
        # fake_llm.py makes any message a note.
        self.assertEqual(draft["items"][0]["fields"], {"text": "Потратил 500 рублей на такси."})
        row = vdaily.psql(f"SELECT input_text || '|' || voice_duration_sec FROM drafts WHERE id = '{draft['id']}'")
        self.assertEqual(row, "Потратил 500 рублей на такси.|5")  # duration measured by STT (4.6 s), not claimed
        again = vdaily.internal("GET", f"/v1/internal/drafts/{draft['id']}?tg_id={self.tg_id}")
        self.assertEqual(again.json()["transcript"], draft["transcript"])

    def test_extraction_answers_carry_the_transcript(self):
        tg_id = 750003
        vdaily.start_user(tg_id)
        nothing = vdaily.voice(tg_id, b"TEXT:LLM:NONE")
        self.assertEqual((nothing.status, nothing.json()["code"]), (422, "NOTHING_TO_SAVE"))
        self.assertEqual(nothing.json()["transcript"], "LLM:NONE")
        failed = vdaily.voice(tg_id, b"TEXT:LLM:FAIL")
        self.assertEqual((failed.status, failed.json()["code"]), (502, "EXTRACTION_FAILED"))
        self.assertEqual(failed.json()["transcript"], "LLM:FAIL")
        # The failure is recorded with the measured duration, not the text.
        row = vdaily.psql("SELECT d.status || '|' || coalesce(d.input_text, '-') || '|' || d.voice_duration_sec "
                          f"FROM drafts d JOIN users u ON u.id = d.user_id WHERE u.tg_id = {tg_id}")
        self.assertEqual(row, "failed|-|5")

    def test_large_upload_reaches_the_recognizer(self):
        # Bigger than Drogon keeps in memory (64 KB): the body goes to a temp file.
        audio = "TEXT:Большое голосовое.\n".encode() + b"\0" * 600_000
        resp = vdaily.voice(self.tg_id, audio)
        self.assertEqual(resp.status, 201)
        self.assertEqual(resp.json()["transcript"], "Большое голосовое.")

    def test_failures_leave_no_draft(self):
        tg_id = 750002
        vdaily.start_user(tg_id)
        cases = [
            (b"EMPTY", 422, "SPEECH_NOT_RECOGNIZED"),
            (b"BAD", 422, "SPEECH_NOT_RECOGNIZED"),
            (b"LONG", 422, "VOICE_TOO_LONG"),
            (b"FAIL", 502, "STT_FAILED"),
            (b"SLOW", 502, "STT_FAILED"),  # STT_TIMEOUT_SECONDS = 2 in tests
            ("TEXT:".encode() + ("я" * 1001).encode(), 422, "TRANSCRIPT_TOO_LONG"),
        ]
        for audio, status, code in cases:
            with self.subTest(code=code, audio=audio[:8]):
                resp = vdaily.voice(tg_id, audio)
                self.assertEqual((resp.status, resp.json()["code"]), (status, code))
        self.assertEqual(drafts_of(tg_id), 0)

    def test_transcript_of_exactly_1000_characters_passes(self):
        resp = vdaily.voice(self.tg_id, ("TEXT:" + "я" * 1000).encode())
        self.assertEqual(resp.status, 201)

    def test_rejected_before_recognition(self):
        # No speech recognition is spent on unknown users or bad requests.
        before = vdaily.stt_count()
        self.assertEqual(vdaily.voice(759999).json()["code"], "USER_NOT_FOUND")
        self.assertEqual(vdaily.voice(self.tg_id, with_file=False).status, 400)
        self.assertEqual(vdaily.voice(self.tg_id, duration="-1").status, 400)
        self.assertEqual(vdaily.stt_count(), before)

    def test_text_drafts_have_no_transcript_field_value(self):
        draft_id, _ = vdaily.seed_draft(self.tg_id, [("task", {"text": "x"})])
        body = vdaily.internal("GET", f"/v1/internal/drafts/{draft_id}?tg_id={self.tg_id}").json()
        self.assertIsNone(body["transcript"])


if __name__ == "__main__":
    unittest.main()
