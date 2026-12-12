"""Liveness probe and the stack itself (NFR-04)."""

import unittest

import vdaily


class HealthTest(unittest.TestCase):
    def test_health_reports_database(self):
        for path in ("/health", "/v1/health"):
            resp = vdaily.request("GET", path)
            self.assertEqual(resp.status, 200, path)
            self.assertEqual(resp.json(), {"status": "ok", "database": "ok"})

    def test_migrations_applied(self):
        self.assertEqual(vdaily.psql("SELECT count(*) FROM expense_categories"), "9")

    def test_security_headers(self):
        resp = vdaily.request("GET", "/v1/health")
        self.assertEqual(resp.headers.get("X-Content-Type-Options"), "nosniff")
        self.assertIsNone(resp.headers.get("Strict-Transport-Security"))
        resp = vdaily.request("GET", "/v1/health", headers={"X-Forwarded-Proto": "https"})
        self.assertIn("max-age=", resp.headers.get("Strict-Transport-Security", ""))


if __name__ == "__main__":
    unittest.main()
