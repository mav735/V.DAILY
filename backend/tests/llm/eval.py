"""Checks the real language model through the real backend: python3 eval.py
(started by scripts/test-llm.sh, which exports the VDAILY_* variables).

Each case of cases.py goes in as a text message of a user in Europe/Moscow;
the draft that comes back is compared with the case. Prints a line per case
and exits non-zero when fewer than MIN_PASS of the cases pass or an answer
takes longer than MAX_SECONDS.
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
TG_ID = 780001


def first(items, category):
    return next((i for i in items if i["category"] == category), None)


def check(case, status, body):
    if case.get("cats") == []:
        return [] if (status, body.get("code")) == (422, "NOTHING_TO_SAVE") else [f"expected NOTHING_TO_SAVE, got {status}"]
    if case.get("cats") is None:  # anything but a failure
        return [] if status in (201, 422) else [f"HTTP {status} {body.get('code')}"]
    if status != 201:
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


def main():
    today = dt.datetime.now(zoneinfo.ZoneInfo("Europe/Moscow")).date()
    tuned, held_out = cases(Dates(today))
    vdaily.start_user(TG_ID, "Europe/Moscow")
    results = []
    for label, group in (("tuned", tuned), ("held-out", held_out)):
        for case in group:
            started = time.monotonic()
            resp = vdaily.text_draft(TG_ID, case["text"])
            took = time.monotonic() - started
            body = resp.json()
            fails = check(case, resp.status, body)
            results.append((label, not fails, took))
            print(f"{'ok  ' if not fails else 'FAIL'} {took:5.2f}s {label:8} {case['text'][:70]}")
            for f in fails:
                print(f"           - {f}")
            if fails and resp.status == 201:
                for item in body["items"]:
                    print(f"           {item['category']}: {item['fields']}")
                if body.get("question"):
                    print(f"           question: {body['question']}")

    times = sorted(t for _, _, t in results)
    passed = sum(ok for _, ok, _ in results)
    for label in ("tuned", "held-out"):
        group = [ok for lab, ok, _ in results if lab == label]
        print(f"{label}: {sum(group)}/{len(group)}")
    print(f"total {passed}/{len(results)}, median {times[len(times) // 2]:.2f} s, max {times[-1]:.2f} s")
    if passed < MIN_PASS * len(results) or times[-1] > MAX_SECONDS:
        print("FAIL: below the bar")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
