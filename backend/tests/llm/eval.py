"""Checks the real language model through the real backend: python3 eval.py
(started by scripts/test-llm.sh, which exports the VDAILY_* variables).

Each case of cases.py goes in as a text message of its own user in
Europe/Moscow, then its follow-ups; the draft that comes back last is
compared with the case. Prints a line per case and exits non-zero when fewer
than MIN_PASS of the cases pass or an answer takes longer than MAX_SECONDS.
"""

import datetime as dt
import os
import sys
import time
import zoneinfo

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "api"))
import vdaily  # noqa: E402
from cases import Dates, cases  # noqa: E402

MIN_PASS = 0.9     # a model may slip on a phrase; a prompt regression slips on many
MAX_SECONDS = 10   # LLM_TIMEOUT_SECONDS of production
TG_ID = 780000  # + the case number: a user per case, so no case answers another's question


def first(items, category):
    return next((i for i in items if i["category"] == category), None)


def check(case, status, body):
    if case.get("status") == "cancelled":
        return [] if status == 200 and body.get("status") == "cancelled" else [f"expected cancelled, got {status} {body.get('status')}"]
    if case.get("cats") == []:
        return [] if (status, body.get("code")) == (422, "NOTHING_TO_SAVE") else [f"expected NOTHING_TO_SAVE, got {status}"]
    if case.get("cats") is None:  # anything but a failure
        return [] if status in (201, 422) else [f"HTTP {status} {body.get('code')}"]
    if status not in (200, 201):
        return [f"HTTP {status} {body.get('code')}"]
    items = body["items"]
    fails = []
    cats = sorted(i["category"] for i in items)
    want = case["cats"]
    if not (want(cats) if callable(want) else cats == sorted(want)):
        return [f"categories {cats}" + ("" if callable(want) else f" != {sorted(want)}")]
    if "status" in case and body["status"] != case["status"]:
        fails.append(f"status {body['status']} != {case['status']}")
    for path, want in case.get("expect", {}).items():
        category, field = path.split(".")
        item = first(items, category)
        got = item["fields"].get(field) if item else None
        ok = want(got) if callable(want) else got == want
        if not ok:
            fails.append(f"{path} = {got!r}" + ("" if callable(want) else f", want {want!r}"))
    return fails


def timed(call, times):
    started = time.monotonic()
    resp = call()
    times.append(time.monotonic() - started)
    return resp


def run(case, tg_id, times):
    """The message, then its follow-ups; the last answer."""
    resp = timed(lambda: vdaily.text_draft(tg_id, case["text"]), times)
    for kind, text in case.get("then", []):
        if resp.status not in (200, 201):
            break
        draft = resp.json()
        if kind == "answer_if_asked" and draft["status"] != "clarifying":
            continue
        if kind == "correct":
            vdaily.internal("POST", f"/v1/internal/drafts/{draft['id']}/correct", {"tg_id": tg_id})
        resp = timed(lambda: vdaily.text_draft(tg_id, text), times)
    return resp


def main():
    today = dt.datetime.now(zoneinfo.ZoneInfo("Europe/Moscow")).date()
    groups = dict(zip(("tuned", "held-out", "follow-up"), cases(Dates(today))))
    results = []
    times = []
    n = 0
    for label, group in groups.items():
        for case in group:
            n += 1
            vdaily.start_user(TG_ID + n, "Europe/Moscow")
            case_times = []
            resp = run(case, TG_ID + n, case_times)
            times += case_times
            took = sum(case_times)
            body = resp.json()
            fails = check(case, resp.status, body)
            results.append((label, not fails))
            steps = " → ".join([case["text"]] + [t for _, t in case.get("then", [])])
            print(f"{'ok  ' if not fails else 'FAIL'} {took:5.2f}s {label:9} {steps[:90]}")
            for f in fails:
                print(f"           - {f}")
            if fails and resp.status in (200, 201) and "items" in body:
                for item in body["items"]:
                    print(f"           {item['category']}: {item['fields']}")
                if body.get("question"):
                    print(f"           question: {body['question']}")

    times.sort()
    passed = sum(ok for _, ok in results)
    for label in groups:
        group = [ok for lab, ok in results if lab == label]
        print(f"{label}: {sum(group)}/{len(group)}")
    print(f"total {passed}/{len(results)}; per request median {times[len(times) // 2]:.2f} s, max {times[-1]:.2f} s")
    if passed < MIN_PASS * len(results) or times[-1] > MAX_SECONDS:
        print("FAIL: below the bar")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
