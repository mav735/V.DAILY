"""Fake language model for scripts/test-api.sh: the OpenAI chat completions API
the backend calls (scripts/test-llm.sh checks the real model).

The user's latest words steer the answer: the message, or after follow-ups
the last answer or correction (the last <<< ... >>> block of the user turn):
  LLM:JSON <answer>  -> <answer> as the message content, verbatim
  LLM:NONE           -> {"items": []}
  LLM:FAIL -> 500    LLM:SLOW -> answers after 5 s
  LLM:GARBAGE -> content that is not JSON    LLM:NOCONTENT -> content null
  anything else      -> one journal entry holding the message
GET /control/count  -> how many completions were requested
GET /control/last   -> the last request: {"body": ..., "authorization": ...}
"""

import json
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

lock = threading.Lock()
count = 0
last = {}


def message_of(body):
    user = next((m["content"] for m in body.get("messages", []) if m.get("role") == "user"), "")
    end = user.rfind("\n>>>")
    start = user.rfind("<<<\n", 0, end)
    return user[start + 4:end] if start >= 0 and end > start else user


def completion(content):
    return {"id": "fake", "object": "chat.completion", "model": "fake",
            "choices": [{"index": 0, "finish_reason": "stop", "message": {"role": "assistant", "content": content}}]}


def journal(text):
    return json.dumps({"items": [{"category": "journal", "fields": {"text": text, "related_date": None},
                                  "question": None}]}, ensure_ascii=False)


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
        with lock:
            if self.path == "/control/count":
                return self.reply(200, {"count": count})
            if self.path == "/control/last":
                return self.reply(200, last)
        return self.reply(404, {"code": "NOT_FOUND"})

    def do_POST(self):
        global count, last
        if self.path != "/v1/chat/completions":
            return self.reply(404, {"error": "unknown path " + self.path})
        body = json.loads(self.rfile.read(int(self.headers.get("Content-Length") or 0)))
        with lock:
            count += 1
            last = {"body": body, "authorization": self.headers.get("Authorization")}
        text = message_of(body)
        if text.startswith("LLM:JSON "):
            return self.reply(200, completion(text[len("LLM:JSON "):]))
        if text == "LLM:NONE":
            return self.reply(200, completion('{"items": []}'))
        if text == "LLM:FAIL":
            return self.reply(500, {"error": {"message": "boom"}})
        if text == "LLM:SLOW":
            time.sleep(5)
        if text == "LLM:GARBAGE":
            return self.reply(200, completion("Конечно! Вот ваши записи: ..."))
        if text == "LLM:NOCONTENT":
            return self.reply(200, completion(None))
        return self.reply(200, completion(journal(text)))


if __name__ == "__main__":
    ThreadingHTTPServer(("0.0.0.0", 8000), Handler).serve_forever()
