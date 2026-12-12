"""A fake Telegram Bot API for the bot's end-to-end tests. Runs as the
`fake-telegram` service of compose.test.yml; the tgbot talks to it instead of
api.telegram.org.

Bot API:  POST /bot<token>/<method>, GET /file/bot<token>/<path>
Control:  POST /control/updates  {update}  -> queue an update for getUpdates
          GET  /control/calls?since=N      -> Bot API calls made by the bot
"""

import json
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

lock = threading.Condition()
updates = []  # queued updates, update_id assigned on arrival
calls = []    # {"method", "params"} in order
next_update_id = 1
next_message_id = 1000


def bot_api(method, params):
    global next_message_id
    with lock:
        if method == "getUpdates":
            offset = int(params.get("offset", 0))
            deadline = time.time() + min(int(params.get("timeout", 0)), 5)
            while True:
                ready = [u for u in updates if u["update_id"] >= offset]
                if ready or time.time() >= deadline:
                    return ready
                lock.wait(timeout=max(deadline - time.time(), 0.05))
        result = True
        if method == "sendMessage":
            next_message_id += 1
            result = {"message_id": next_message_id, "chat": {"id": params.get("chat_id")}}
        elif method == "getFile":
            result = {"file_id": params["file_id"], "file_path": "voice/" + params["file_id"] + ".oga"}
        calls.append({"method": method, "params": params, "result": result})
        return result


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, status, body, content_type="application/json"):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def body(self):
        length = int(self.headers.get("Content-Length") or 0)
        raw = self.rfile.read(length) if length else b"{}"
        return json.loads(raw or b"{}")

    def do_GET(self):
        url = urlparse(self.path)
        if url.path == "/health":
            return self.reply(200, {"ok": True})
        if url.path == "/control/calls":
            since = int(parse_qs(url.query).get("since", ["0"])[0])
            with lock:
                return self.reply(200, calls[since:])
        if url.path.startswith("/file/bot"):
            with lock:
                calls.append({"method": "download", "params": {"path": url.path.split("/", 3)[3]}})
            return self.reply(200, b"OggS-fake-voice", "application/octet-stream")
        return self.reply(404, {"ok": False, "error_code": 404, "description": "Not Found"})

    def do_POST(self):
        global next_update_id
        url = urlparse(self.path)
        if url.path == "/control/updates":
            update = self.body()
            with lock:
                update["update_id"] = next_update_id
                next_update_id += 1
                updates.append(update)
                lock.notify_all()
            return self.reply(200, {"update_id": update["update_id"]})
        if url.path.startswith("/bot"):
            method = url.path.rsplit("/", 1)[1]
            return self.reply(200, {"ok": True, "result": bot_api(method, self.body())})
        return self.reply(404, {"ok": False, "error_code": 404, "description": "Not Found"})


if __name__ == "__main__":
    ThreadingHTTPServer(("0.0.0.0", 8081), Handler).serve_forever()
