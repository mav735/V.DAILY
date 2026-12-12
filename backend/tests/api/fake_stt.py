"""Fake speech recognition service for scripts/test-api.sh (same API as stt/server.py).

The uploaded bytes steer the answer:
  TEXT:<utf-8 text>[\\n<padding>]  -> that text
  EMPTY -> ""     FAIL -> 500     SLOW -> answers after 5 s
  LONG  -> 413    BAD  -> 400     anything else -> DEFAULT_TEXT
GET /control/count returns how many transcriptions were requested.
"""

import json
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

DEFAULT_TEXT = "Тестовое голосовое сообщение."
lock = threading.Lock()
count = 0


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        pass

    def reply(self, status, body):
        data = json.dumps(body, ensure_ascii=False).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path == "/health":
            return self.reply(200, {"status": "ok"})
        if self.path == "/control/count":
            with lock:
                return self.reply(200, {"count": count})
        return self.reply(404, {"code": "NOT_FOUND"})

    def do_POST(self):
        global count
        audio = self.rfile.read(int(self.headers.get("Content-Length") or 0))
        with lock:
            count += 1
        if audio.startswith(b"TEXT:"):
            text = audio[5:].split(b"\n", 1)[0].decode()
            return self.reply(200, {"text": text, "duration_sec": 4.6})
        if audio == b"EMPTY":
            return self.reply(200, {"text": "", "duration_sec": 1.0})
        if audio == b"FAIL":
            return self.reply(500, {"code": "INTERNAL_ERROR"})
        if audio == b"SLOW":
            time.sleep(5)
            return self.reply(200, {"text": "слишком поздно", "duration_sec": 1.0})
        if audio == b"LONG":
            return self.reply(413, {"code": "AUDIO_TOO_LONG"})
        if audio == b"BAD":
            return self.reply(400, {"code": "BAD_AUDIO"})
        return self.reply(200, {"text": DEFAULT_TEXT, "duration_sec": 3.0})


if __name__ == "__main__":
    ThreadingHTTPServer(("0.0.0.0", 8000), Handler).serve_forever()
