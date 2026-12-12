#!/usr/bin/env bash
# The real language model through the real backend: backend/tests/llm/eval.py
# sends ~50 diary phrases as text messages, some with answers and corrections
# after them (I11), and checks the proposed entries.
# Not part of CI (it needs the model); run it after changing the prompt
# (backend/resources/extract_prompt.txt), the model or its server.
#
# The model is whatever these point at (defaults: the local Qwen on sancock
# behind the docker bridge relay, see README):
#   VDAILY_LLM_URL VDAILY_LLM_MODEL VDAILY_LLM_API_KEY VDAILY_LLM_THINKING
# VDAILY_NO_BUILD=1 reuses an already built vdaily-backend:local image.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
project="vdaily-llm-test-$$"
env_file="$(mktemp)"
override="$(mktemp --suffix=.yml)"

compose() { docker compose -p "$project" --env-file "$env_file" -f "$root/compose.yml" -f "$root/compose.test.yml" -f "$override" "$@"; }

cleanup() {
    status=$?
    if [ "$status" -ne 0 ]; then
        compose logs --no-color backend 2>/dev/null | tail -n 60 || true
    fi
    compose down -v --remove-orphans >/dev/null 2>&1 || true
    rm -f "$env_file" "$override"
    exit "$status"
}
trap cleanup EXIT

cat >"$env_file" <<'ENV'
POSTGRES_DB=vdaily
POSTGRES_USER=vdaily
POSTGRES_PASSWORD=vdaily-test
INTERNAL_API_SECRET=test-internal-secret-0123456789abcdef
TELEGRAM_BOT_TOKEN=123456:TEST-token-for-initdata-hmac
BACKEND_PORT=0
DRAFTS_PER_MINUTE=0
ENV

# The real model in place of compose.test.yml's fake one.
cat >"$override" <<YML
services:
  backend:
    environment:
      LLM_URL: "${VDAILY_LLM_URL:-http://172.17.0.1:18082/v1}"
      LLM_MODEL: "${VDAILY_LLM_MODEL:-qwen4}"
      LLM_API_KEY: "${VDAILY_LLM_API_KEY:-}"
      LLM_THINKING: "${VDAILY_LLM_THINKING:-off}"
      LLM_TIMEOUT_SECONDS: 30
YML

build_flag=--build
[ "${VDAILY_NO_BUILD:-0}" = 1 ] && build_flag=--no-build
compose up -d --wait --wait-timeout 300 "$build_flag" backend

set -a
# shellcheck disable=SC1090
. "$env_file"
set +a
VDAILY_API_URL="http://$(compose port backend 8080)"
export VDAILY_API_URL

python3 "$root/backend/tests/llm/eval.py"
