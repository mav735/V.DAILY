"""V.DAILY speech recognition service (plan task I04, FR-03).

Turns a Telegram voice message (OGG/Opus, or anything ffmpeg reads) into
Russian text with GigaAM v4 on the CPU. Only the backend calls it, over the
compose network; the port is never published.

    POST /v1/transcribe   body: the audio bytes
        200 {"text": "Потратил 500 рублей на такси.", "duration_sec": 2.4}
            text has punctuation and numbers as digits; "" when no speech
        400 {"code": "BAD_AUDIO"}       empty body or ffmpeg cannot decode it
        413 {"code": "AUDIO_TOO_LONG"}  over STT_MAX_SECONDS or STT_MAX_BYTES
        500 {"code": "INTERNAL_ERROR"}
    GET /health           200 once the model is loaded (before listening)

Settings (environment): STT_MODEL (v4_rnnt), STT_THREADS (2),
STT_MAX_SECONDS (180), STT_MAX_BYTES (2000000), STT_PORT (8000), LOG_LEVEL.
Transcripts are personal data: they are never logged.
"""

import json
import logging
import os
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from errors import AudioTooLong, BadAudio

log = logging.getLogger("stt")


def make_handler(recognizer, max_bytes):
    """Request handler bound to a recognizer with transcribe(bytes) -> (text, seconds)."""
    # One recognition at a time: the model already uses every STT_THREADS core,
    # and a queue is fairer than threads fighting over them.
    model_lock = threading.Lock()

    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def version_string(self):  # no Python version in the Server header
            return "stt"

        def log_message(self, fmt, *args):  # access log off: our own lines below
            pass

        def reply(self, status, body):
            data = json.dumps(body, ensure_ascii=False).encode()
            self.send_response(status)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            if status >= 400:
                self.send_header("Connection", "close")
                self.close_connection = True
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self):
            if self.path == "/health":
                return self.reply(200, {"status": "ok"})
            return self.reply(404, {"code": "NOT_FOUND"})

        def do_POST(self):
            if self.path != "/v1/transcribe":
                return self.reply(404, {"code": "NOT_FOUND"})
            try:
                length = int(self.headers.get("Content-Length", ""))
            except ValueError:
                return self.reply(400, {"code": "BAD_AUDIO", "message": "Content-Length required."})
            if length > max_bytes:
                return self.reply(413, {"code": "AUDIO_TOO_LONG", "message": f"Over {max_bytes} bytes."})
            if length <= 0:
                return self.reply(400, {"code": "BAD_AUDIO", "message": "Empty body."})
            audio = self.rfile.read(length)

            started = time.monotonic()
            try:
                with model_lock:
                    waited = time.monotonic() - started
                    text, seconds = recognizer.transcribe(audio)
            except BadAudio:
                log.info("rejected %d bytes: not decodable audio", length)
                return self.reply(400, {"code": "BAD_AUDIO", "message": "Cannot decode the audio."})
            except AudioTooLong as e:
                log.info("rejected %s s of audio: too long", e)
                return self.reply(413, {"code": "AUDIO_TOO_LONG", "message": "The audio is too long."})
            except Exception:
                log.exception("recognition failed")
                return self.reply(500, {"code": "INTERNAL_ERROR", "message": "Recognition failed."})
            log.info("%.1f s of audio -> %d chars in %.2f s (queued %.2f s)",
                     seconds, len(text), time.monotonic() - started, waited)
            return self.reply(200, {"text": text, "duration_sec": round(seconds, 2)})

    return Handler


def env_int(name, default):
    raw = os.environ.get(name, "")
    if raw == "":
        return default
    try:
        value = int(raw)
    except ValueError:
        sys.exit(f"stt: {name} must be an integer, got {raw!r}")
    if value <= 0:
        sys.exit(f"stt: {name} must be positive")
    return value


def main():
    logging.basicConfig(level=os.environ.get("LOG_LEVEL", "INFO").upper(),
                        format="%(asctime)s %(levelname)s %(name)s: %(message)s")
    model = os.environ.get("STT_MODEL", "v4_rnnt")
    threads = env_int("STT_THREADS", 2)
    max_seconds = env_int("STT_MAX_SECONDS", 180)
    max_bytes = env_int("STT_MAX_BYTES", 2_000_000)
    port = env_int("STT_PORT", 8000)

    from recognizer import GigaAMRecognizer  # torch is heavy: not needed by the tests

    started = time.monotonic()
    recognizer = GigaAMRecognizer(model, threads=threads, max_seconds=max_seconds)
    log.info("model %s ready in %.1f s, %d threads; listening on :%d", model, time.monotonic() - started,
             threads, port)
    ThreadingHTTPServer(("0.0.0.0", port), make_handler(recognizer, max_bytes)).serve_forever()


if __name__ == "__main__":
    main()
