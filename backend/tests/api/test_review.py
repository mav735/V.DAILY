"""Review before saving (I11: FR-07, FR-08, FR-10, FR-12) against fake_llm.py:
answers to the draft's question, corrections after «Исправить», saving and
cancelling. The fake answers what the last answer or correction tells it."""

import json
import unittest

import vdaily
from test_extraction import today


def finance(amount_rub, description="Такси", question=None):
    fields = {"amount_rub": amount_rub, "expense_category": "transport", "date": today(), "description": description}
    return ("finance", fields, question) if question else ("finance", fields)


def note(text):
    return ("journal", {"text": text, "related_date": None})


def post(path, tg_id, **body):
    return vdaily.internal("POST", path, {"tg_id": tg_id, **body})


def draft_row(draft_id, column):
    return vdaily.psql(f"SELECT {column} FROM drafts WHERE id = '{draft_id}'")


class ReviewTest(unittest.TestCase):
    next_tg_id = 770000

    def setUp(self):
        ReviewTest.next_tg_id += 10
        self.tg_id = ReviewTest.next_tg_id
        vdaily.start_user(self.tg_id, "Europe/Moscow")

    def draft(self, *items, status=201):
        resp = vdaily.text_draft(self.tg_id, vdaily.llm_answer(*items))
        self.assertEqual(resp.status, status, resp.body)
        return resp.json()

    def test_fr10_the_next_message_answers_the_question(self):
        asked = self.draft(finance(None, question="Сколько потратили на такси?"))
        self.assertEqual(asked["status"], "clarifying")
        item_id = asked["items"][0]["id"]

        answer = vdaily.llm_answer(finance(350))
        resp = vdaily.text_draft(self.tg_id, answer)
        self.assertEqual(resp.status, 200, resp.body)  # the same draft, not a new one
        draft = resp.json()
        self.assertEqual((draft["id"], draft["status"], draft["question"]), (asked["id"], "proposed", None))
        self.assertEqual(draft["items"][0]["id"], item_id)
        self.assertEqual(draft["items"][0]["fields"]["amount_minor"], 35000)
        # Filling in what was asked is not a correction (M-03).
        self.assertFalse(draft["items"][0]["edited"])

        # The model re-read the message with the question and the answer.
        message = vdaily.psql(f"SELECT input_text FROM drafts WHERE id = '{asked['id']}'")
        self.assertEqual(vdaily.llm_last()["body"]["messages"][1]["content"],
                         f"Сообщение:\n<<<\n{message}\n>>>\n\nВопрос 1: Сколько потратили на такси?\n"
                         f"Ответ 1:\n<<<\n{answer}\n>>>")
        followups = json.loads(draft_row(asked["id"], "followups"))
        self.assertEqual(followups, [{"kind": "answer", "question": "Сколько потратили на такси?", "answer": answer}])

        saved = post(f"/v1/internal/drafts/{asked['id']}/confirm", self.tg_id)
        self.assertEqual(saved.status, 200, saved.body)
        self.assertEqual(vdaily.psql(f"SELECT amount_minor FROM expenses WHERE entry_id = '{saved.json()['entry_ids'][0]}'"),
                         "35000")

    def test_a_missing_field_is_named_for_the_model(self):
        asked = self.draft(finance(None))  # no wording from the model
        self.assertIsNone(asked["question"]["text"])
        vdaily.text_draft(self.tg_id, vdaily.llm_answer(finance(100)))
        self.assertIn("Вопрос 1: Не хватает: сумма (запись 1, трата).",
                      vdaily.llm_last()["body"]["messages"][1]["content"])

    def test_fr07_correction_in_words(self):
        proposed = self.draft(finance(550), note("Хороший день"))
        self.assertEqual(proposed["status"], "proposed")

        resp = post(f"/v1/internal/drafts/{proposed['id']}/correct", self.tg_id)
        self.assertEqual(resp.status, 200, resp.body)
        waiting = resp.json()
        self.assertEqual(waiting["status"], "clarifying")
        self.assertEqual(waiting["question"], {"item_id": None, "field": "correction", "text": None})
        self.assertEqual(waiting["items"], proposed["items"])

        correction = vdaily.llm_answer(finance(500), note("Хороший день"))
        resp = vdaily.text_draft(self.tg_id, correction)
        self.assertEqual(resp.status, 200, resp.body)
        draft = resp.json()
        self.assertEqual(draft["status"], "proposed")
        self.assertEqual(draft["items"][0]["fields"]["amount_minor"], 50000)
        # The first proposal is kept, so the item counts as edited (M-03).
        self.assertEqual([i["edited"] for i in draft["items"]], [True, False])
        self.assertEqual(vdaily.psql(f"SELECT proposed_fields->>'amount_minor' FROM draft_items "
                                     f"WHERE id = '{draft['items'][0]['id']}'"), "55000")
        self.assertIn(f"\n\nИсправление 1:\n<<<\n{correction}\n>>>",
                      vdaily.llm_last()["body"]["messages"][1]["content"])

        # FR-07 AC: what is saved is the corrected amount.
        saved = post(f"/v1/internal/drafts/{proposed['id']}/confirm", self.tg_id)
        self.assertEqual(saved.status, 200, saved.body)
        self.assertEqual([i["fields"].get("amount_minor") for i in saved.json()["items"]], [50000, None])
        self.assertEqual(vdaily.psql(f"SELECT amount_minor FROM expenses WHERE entry_id = '{saved.json()['entry_ids'][0]}'"),
                         "50000")

    def test_a_correction_can_add_and_remove_entries(self):
        proposed = self.draft(finance(550), note("Хороший день"))
        post(f"/v1/internal/drafts/{proposed['id']}/correct", self.tg_id)
        draft = vdaily.text_draft(self.tg_id, vdaily.llm_answer(note("Хороший день"))).json()
        self.assertEqual([i["category"] for i in draft["items"]], ["journal"])
        self.assertEqual(vdaily.psql(f"SELECT count(*) FROM draft_items WHERE draft_id = '{proposed['id']}'"), "1")

        post(f"/v1/internal/drafts/{proposed['id']}/correct", self.tg_id)
        draft = vdaily.text_draft(self.tg_id, vdaily.llm_answer(note("Хороший день"), finance(90, "Хлеб"))).json()
        self.assertEqual([i["category"] for i in draft["items"]], ["journal", "finance"])
        self.assertEqual([i["position"] for i in draft["items"]], [0, 1])

    def test_removing_every_entry_cancels_the_draft(self):
        proposed = self.draft(finance(550))
        post(f"/v1/internal/drafts/{proposed['id']}/correct", self.tg_id)
        resp = vdaily.text_draft(self.tg_id, "LLM:NONE")
        self.assertEqual(resp.status, 200, resp.body)
        self.assertEqual(resp.json()["status"], "cancelled")
        self.assertEqual(post(f"/v1/internal/drafts/{proposed['id']}/confirm", self.tg_id).status, 409)

    def test_save_as_is_while_a_correction_is_awaited(self):
        proposed = self.draft(finance(550))
        post(f"/v1/internal/drafts/{proposed['id']}/correct", self.tg_id)
        saved = post(f"/v1/internal/drafts/{proposed['id']}/confirm", self.tg_id)
        self.assertEqual(saved.status, 200, saved.body)
        self.assertEqual(draft_row(proposed["id"], "status || '|' || coalesce(question::text, 'null')"), "saved|null")
        # FR-12: again, the same entries and nothing new.
        again = post(f"/v1/internal/drafts/{proposed['id']}/confirm", self.tg_id)
        self.assertEqual(again.json()["entry_ids"], saved.json()["entry_ids"])

    def test_a_question_blocks_saving(self):
        asked = self.draft(finance(None))
        resp = post(f"/v1/internal/drafts/{asked['id']}/confirm", self.tg_id)
        self.assertEqual((resp.status, resp.json()["code"]), (409, "DRAFT_NOT_EDITABLE"))
        # «Исправить» on a draft that waits for an answer changes nothing.
        resp = post(f"/v1/internal/drafts/{asked['id']}/correct", self.tg_id)
        self.assertEqual(resp.status, 200)
        self.assertEqual(resp.json()["question"]["field"], "amount_minor")

    def test_correct_is_refused_where_it_makes_no_sense(self):
        proposed = self.draft(finance(550))
        other = self.tg_id + 1
        vdaily.start_user(other)
        self.assertEqual(post(f"/v1/internal/drafts/{proposed['id']}/correct", other).status, 404)
        self.assertEqual(post("/v1/internal/drafts/not-a-uuid/correct", self.tg_id).status, 404)
        self.assertEqual(vdaily.internal("POST", f"/v1/internal/drafts/{proposed['id']}/correct", {}).status, 400)
        post(f"/v1/internal/drafts/{proposed['id']}/confirm", self.tg_id)
        resp = post(f"/v1/internal/drafts/{proposed['id']}/correct", self.tg_id)
        self.assertEqual((resp.status, resp.json()["code"]), (409, "DRAFT_NOT_EDITABLE"))

        old, _ = vdaily.seed_draft(self.tg_id, [("journal", {"text": "x"})], expired=True)
        resp = post(f"/v1/internal/drafts/{old}/correct", self.tg_id)
        self.assertEqual((resp.status, resp.json()["code"]), (409, "DRAFT_EXPIRED"))

    def test_model_failure_leaves_the_draft_as_it_was(self):
        asked = self.draft(finance(None))
        drafts_before = vdaily.psql(f"SELECT count(*) FROM drafts WHERE user_id = (SELECT id FROM users WHERE tg_id = {self.tg_id})")
        resp = vdaily.text_draft(self.tg_id, "LLM:FAIL")
        self.assertEqual((resp.status, resp.json()["code"]), (502, "EXTRACTION_FAILED"))
        self.assertEqual(draft_row(asked["id"], "status || '|' || followups::text"), "clarifying|[]")
        # No 'failed' draft: the user's draft is still there to answer.
        self.assertEqual(vdaily.psql(f"SELECT count(*) FROM drafts WHERE user_id = (SELECT id FROM users WHERE tg_id = {self.tg_id})"),
                         drafts_before)

    def test_only_a_recent_latest_draft_takes_answers(self):
        asked = self.draft(finance(None))
        # Half an hour later the message is a new one.
        vdaily.psql(f"UPDATE drafts SET updated_at = now() - interval '31 minutes' WHERE id = '{asked['id']}'")
        newer = self.draft(note("Новая мысль"))
        self.assertNotEqual(newer["id"], asked["id"])
        # The clarifying draft is fresh again but no longer the latest one.
        vdaily.psql(f"UPDATE drafts SET updated_at = now() - interval '1 minute' WHERE id = '{asked['id']}'")
        third = self.draft(note("Ещё мысль"))
        self.assertNotIn(third["id"], (asked["id"], newer["id"]))

    def test_follow_ups_are_limited(self):
        asked = self.draft(finance(None))
        five = json.dumps([{"kind": "answer", "question": "?", "answer": "не знаю"}] * 5)
        vdaily.psql(f"UPDATE drafts SET followups = '{five}' WHERE id = '{asked['id']}'")
        resp = post(f"/v1/internal/drafts/{asked['id']}/clarify", self.tg_id, answer="300")
        self.assertEqual((resp.status, resp.json()["code"]), (422, "TOO_MANY_FOLLOWUPS"))
        # The chat goes on: the next message starts a new draft.
        self.assertNotEqual(self.draft(note("Новая мысль"))["id"], asked["id"])

    def test_clarify_endpoint(self):
        asked = self.draft(finance(None))
        path = f"/v1/internal/drafts/{asked['id']}/clarify"
        self.assertEqual(post(path, self.tg_id).status, 400)
        self.assertEqual(post(path, self.tg_id, answer=" ").json()["code"], "EMPTY_MESSAGE")
        self.assertEqual(post(path, self.tg_id, answer="я" * 1001).json()["code"], "MESSAGE_TOO_LONG")
        self.assertEqual(post("/v1/internal/drafts/00000000-0000-0000-0000-000000000000/clarify", self.tg_id,
                              answer="1").status, 404)
        resp = post(path, self.tg_id, answer=vdaily.llm_answer(finance(120)))
        self.assertEqual(resp.status, 200, resp.body)
        self.assertEqual(resp.json()["items"][0]["fields"]["amount_minor"], 12000)
        resp = post(path, self.tg_id, answer="ещё")
        self.assertEqual((resp.status, resp.json()["code"]), (409, "DRAFT_NOT_EDITABLE"))

        old, _ = vdaily.seed_draft(self.tg_id, [("journal", {"text": "x"})], status="clarifying", expired=True)
        resp = post(f"/v1/internal/drafts/{old}/clarify", self.tg_id, answer="1")
        self.assertEqual((resp.status, resp.json()["code"]), (409, "DRAFT_EXPIRED"))

    def test_a_voice_answer_shows_what_was_heard(self):
        asked = self.draft(finance(None))
        heard = vdaily.llm_answer(finance(200))
        resp = vdaily.voice(self.tg_id, b"TEXT:" + heard.encode())
        self.assertEqual(resp.status, 200, resp.body)
        draft = resp.json()
        self.assertEqual(draft["id"], asked["id"])
        self.assertEqual(draft["transcript"], heard)
        self.assertEqual(draft["source"], "text")  # the draft is still the text message

    def test_dates_of_a_follow_up_are_read_from_the_day_of_the_message(self):
        asked = self.draft(finance(None))
        vdaily.psql(f"UPDATE drafts SET created_at = now() - interval '1 day' WHERE id = '{asked['id']}'")
        vdaily.text_draft(self.tg_id, vdaily.llm_answer(finance(100)))
        system = vdaily.llm_last()["body"]["messages"][0]["content"]
        self.assertIn(f"Сегодня {today(days=-1)}", system)


if __name__ == "__main__":
    unittest.main()
