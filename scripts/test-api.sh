#!/usr/bin/env bash
# API tests against the real stack: postgres -> migrate -> backend -> tgbot
# (polling a fake Telegram, compose.test.yml) in a throwaway compose project,
# then backend/tests/api (Python stdlib, no pip).
# Needs docker and python3. Extra arguments go to unittest, e.g.
#   scripts/test-api.sh -k health
# VDAILY_NO_BUILD=1 reuses already built vdaily-backend:local and
# vdaily-tgbot:local images (CI).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
project="vdaily-api-test-$$"
env_file="$(mktemp)"

compose() { docker compose -p "$project" --env-file "$env_file" -f "$root/compose.yml" -f "$root/compose.test.yml" --profile bot "$@"; }

cleanup() {
    status=$?
    if [ "$status" -ne 0 ]; then
        compose logs --no-color backend tgbot 2>/dev/null | tail -n 120 || true
    fi
    compose down -v --remove-orphans >/dev/null 2>&1 || true
    rm -f "$env_file"
    exit "$status"
}
trap cleanup EXIT

# Test-only secrets. The bot token is only an HMAC key for initData here.
cat >"$env_file" <<'EOF'
POSTGRES_DB=vdaily
POSTGRES_USER=vdaily
POSTGRES_PASSWORD=vdaily-test
INTERNAL_API_SECRET=test-internal-secret-0123456789abcdef
TELEGRAM_BOT_TOKEN=123456:TEST-token-for-initdata-hmac
CORS_ALLOWED_ORIGINS=https://miniapp.test
BACKEND_PORT=0
DRAFT_PURGE_INTERVAL_SECONDS=1
EOF

build_flag=--build
[ "${VDAILY_NO_BUILD:-0}" = 1 ] && build_flag=--no-build
compose up -d --wait --wait-timeout 300 "$build_flag"

set -a
# shellcheck disable=SC1090
. "$env_file"
set +a
VDAILY_API_URL="http://$(compose port backend 8080)"
VDAILY_FAKE_TELEGRAM_URL="http://$(compose port fake-telegram 8081)"
VDAILY_FAKE_STT_URL="http://$(compose port stt 8000)"
VDAILY_FAKE_LLM_URL="http://$(compose port llm 8000)"
VDAILY_COMPOSE_PROJECT="$project"
VDAILY_COMPOSE_ENV_FILE="$env_file"
VDAILY_ROOT="$root"
VDAILY_COMPOSE_FILES="$root/compose.yml:$root/compose.test.yml"
export VDAILY_API_URL VDAILY_FAKE_TELEGRAM_URL VDAILY_FAKE_STT_URL VDAILY_FAKE_LLM_URL VDAILY_COMPOSE_PROJECT VDAILY_COMPOSE_ENV_FILE VDAILY_ROOT VDAILY_COMPOSE_FILES

cd "$root/backend/tests/api"
python3 -m unittest discover -s . -p 'test_*.py' "$@"
