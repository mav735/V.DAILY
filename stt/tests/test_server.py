"""HTTP behaviour of the STT service with a stub recognizer (no torch needed):
python3 -m unittest discover -s stt/tests"""

import http.client
import json
import os
import sys
import threading
import unittest
from http.server import ThreadingHTTPServer

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from errors import AudioTooLong, BadAudio  # noqa: E402
import server  # noqa: E402

SECRET_TEXT = "Потратил 500 рублей на такси."


class StubRecognizer:
    def transcribe(self, audio):
        if audio == b"bad":
            raise BadAudio()
        if audio == b"long":
            raise AudioTooLong("200.0")
        if audio == b"boom":
            raise RuntimeError("model exploded")
        if audio == b"silence":
            return "", 1.0
        return SECRET_TEXT, 2.4


class ServerTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.httpd = ThreadingHTTPServer(("127.0.0.1", 0), server.make_handler(StubRecognizer(), max_bytes=1000))
        threading.Thread(target=cls.httpd.serve_forever, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.httpd.shutdown()
        cls.httpd.server_close()

    def call(self, method, path, body=None, headers=None):
        conn = http.client.HTTPConnection("127.0.0.1", self.httpd.server_address[1], timeout=5)
        conn.request(method, path, body=body, headers=headers or {})
        resp = conn.getresponse()
        data = resp.read()
        conn.close()
        return resp.status, json.loads(data), resp

    def test_health(self):
        self.assertEqual(self.call("GET", "/health")[:2], (200, {"status": "ok"}))

    def test_transcribes(self):
        status, body, _ = self.call("POST", "/v1/transcribe", b"OggS...")
        self.assertEqual(status, 200)
        self.assertEqual(body, {"text": SECRET_TEXT, "duration_sec": 2.4})

    def test_silence_is_empty_text(self):
        self.assertEqual(self.call("POST", "/v1/transcribe", b"silence")[1]["text"], "")

    def test_errors(self):
        self.assertEqual(self.call("POST", "/v1/transcribe", b"bad")[:2][1]["code"], "BAD_AUDIO")
        self.assertEqual(self.call("POST", "/v1/transcribe", b"long")[0], 413)
        status, body, _ = self.call("POST", "/v1/transcribe", b"x" * 1001)
        self.assertEqual((status, body["code"]), (413, "AUDIO_TOO_LONG"))
        self.assertEqual(self.call("POST", "/v1/transcribe", b"")[0], 400)
        with self.assertLogs("stt", "ERROR"):
            status, body, _ = self.call("POST", "/v1/transcribe", b"boom")
        self.assertEqual((status, body["code"]), (500, "INTERNAL_ERROR"))
        self.assertEqual(self.call("POST", "/v1/other", b"x")[0], 404)
        self.assertEqual(self.call("GET", "/")[0], 404)

    def test_transcript_is_not_logged(self):
        with self.assertLogs("stt", "INFO") as logs:
            self.call("POST", "/v1/transcribe", b"OggS...")
        self.assertNotIn("такси", "\n".join(logs.output))

    def test_no_version_in_server_header(self):
        _, _, resp = self.call("GET", "/health")
        self.assertEqual(resp.getheader("Server"), "stt")


class EnvTest(unittest.TestCase):
    def test_env_int(self):
        os.environ["STT_TEST_INT"] = "4"
        self.assertEqual(server.env_int("STT_TEST_INT", 2), 4)
        os.environ["STT_TEST_INT"] = ""
        self.assertEqual(server.env_int("STT_TEST_INT", 2), 2)
        for bad in ("x", "0", "-1"):
            os.environ["STT_TEST_INT"] = bad
            with self.assertRaises(SystemExit):
                server.env_int("STT_TEST_INT", 2)
        del os.environ["STT_TEST_INT"]


if __name__ == "__main__":
    unittest.main()
