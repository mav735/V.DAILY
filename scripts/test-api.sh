#!/usr/bin/env bash
# API tests against the real stack: postgres -> migrate -> backend in a
# throwaway compose project, then backend/tests/api (Python stdlib, no pip).
# Needs docker and python3. Extra arguments go to unittest, e.g.
#   scripts/test-api.sh -k health
# VDAILY_NO_BUILD=1 reuses an already built vdaily-backend:local image (CI).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
project="vdaily-api-test-$$"
env_file="$(mktemp)"

cleanup() {
    status=$?
    if [ "$status" -ne 0 ]; then
        docker compose -p "$project" --env-file "$env_file" -f "$root/compose.yml" logs --no-color backend 2>/dev/null | tail -n 80 || true
    fi
    docker compose -p "$project" --env-file "$env_file" -f "$root/compose.yml" down -v --remove-orphans >/dev/null 2>&1 || true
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
EOF

compose() { docker compose -p "$project" --env-file "$env_file" -f "$root/compose.yml" "$@"; }

build_flag=--build
[ "${VDAILY_NO_BUILD:-0}" = 1 ] && build_flag=--no-build
compose up -d --wait --wait-timeout 180 "$build_flag" postgres migrate backend

set -a
# shellcheck disable=SC1090
. "$env_file"
set +a
VDAILY_API_URL="http://$(compose port backend 8080)"
VDAILY_COMPOSE_PROJECT="$project"
VDAILY_COMPOSE_ENV_FILE="$env_file"
VDAILY_ROOT="$root"
export VDAILY_API_URL VDAILY_COMPOSE_PROJECT VDAILY_COMPOSE_ENV_FILE VDAILY_ROOT

cd "$root/backend/tests/api"
python3 -m unittest discover -s . -p 'test_*.py' "$@"
