"""Checks a running STT service with the real model: python3 smoke.py http://127.0.0.1:PORT

Each fixture must come back close to its reference (word error rate), and a
~60 s message must fit the NFR-02 budget. Prints a line per file."""

import json
import os
import re
import sys
import time
import urllib.error
import urllib.request

FIXTURES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fixtures")
MAX_WER_EACH = 0.25   # one hard sentence must not fail the run
MAX_WER_TOTAL = 0.10  # the benchmark gave about 3% on FLEURS
MAX_SECONDS_60S = 15  # NFR-02: 20 s for recognition and extraction together


def norm(text):
    text = text.lower().replace("ё", "е")
    return re.sub(r"[^\w]+", " ", text).split()


def errors(ref, hyp):
    """Word-level Levenshtein distance."""
    prev = list(range(len(hyp) + 1))
    for i, r in enumerate(ref, 1):
        cur = [i]
        for j, h in enumerate(hyp, 1):
            cur.append(min(prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (r != h)))
        prev = cur
    return prev[-1]


def post(base, body):
    req = urllib.request.Request(base + "/v1/transcribe", data=body, method="POST",
                                 headers={"Content-Type": "application/octet-stream"})
    try:
        with urllib.request.urlopen(req, timeout=120) as resp:
            return resp.status, json.loads(resp.read())
    except urllib.error.HTTPError as e:
        with e:
            return e.code, json.loads(e.read())


def main(base):
    failures = []
    total_err = total_words = 0
    for ref in json.load(open(os.path.join(FIXTURES, "refs.json"))):
        audio = open(os.path.join(FIXTURES, ref["file"]), "rb").read()
        started = time.monotonic()
        status, body = post(base, audio)
        took = time.monotonic() - started
        if status != 200:
            failures.append(f"{ref['file']}: HTTP {status} {body}")
            continue
        words = norm(ref["text"])
        err = errors(words, norm(body["text"]))
        total_err += err
        total_words += len(words)
        wer = err / len(words)
        print(f"{ref['file']:14} {ref['seconds']:5.1f} s audio  {took:5.2f} s  WER {wer:6.1%}  {body['text'][:70]}")
        if wer > MAX_WER_EACH:
            failures.append(f"{ref['file']}: WER {wer:.1%}")
        if ref["seconds"] > 50 and took > MAX_SECONDS_60S:
            failures.append(f"{ref['file']}: {took:.1f} s for {ref['seconds']} s of audio")
    total = total_err / max(total_words, 1)
    print(f"total WER {total:.1%}")
    if total > MAX_WER_TOTAL:
        failures.append(f"total WER {total:.1%}")

    status, body = post(base, b"this is not audio")
    if (status, body.get("code")) != (400, "BAD_AUDIO"):
        failures.append(f"garbage upload: HTTP {status} {body}")

    for f in failures:
        print("FAIL", f)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
