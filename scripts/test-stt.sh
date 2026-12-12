#!/usr/bin/env bash
# Starts the real speech recognition container and checks it on the
# fixtures in stt/tests/fixtures (accuracy and time, see stt/tests/smoke.py).
# VDAILY_NO_BUILD=1 uses an already built vdaily-stt:local (CI).
set -euo pipefail
cd "$(dirname "$0")/.."

image=vdaily-stt:local
name="vdaily-stt-test-$$"
python3 -m unittest discover -s stt/tests -p 'test_*.py'
if [ "${VDAILY_NO_BUILD:-}" != 1 ]; then
  docker build -f docker/dockerfiles/stt.Dockerfile -t "$image" .
fi

cleanup() { docker rm -f "$name" >/dev/null 2>&1 || true; }
trap cleanup EXIT
# The same limits as in compose.yml.
docker run -d --name "$name" --cpus 2 --memory 3g --read-only --tmpfs /tmp \
  -e STT_THREADS=2 -p 127.0.0.1::8000 "$image" >/dev/null
port=$(docker port "$name" 8000/tcp | head -1 | sed 's/.*://')

for _ in $(seq 120); do
  if curl -fsS "http://127.0.0.1:$port/health" >/dev/null 2>&1; then break; fi
  if [ "$(docker inspect -f '{{.State.Running}}' "$name")" != true ]; then break; fi
  sleep 1
done
if ! curl -fsS "http://127.0.0.1:$port/health" >/dev/null 2>&1; then
  docker logs "$name"; echo "stt did not become healthy"; exit 1
fi

status=0
python3 stt/tests/smoke.py "http://127.0.0.1:$port" || status=$?
docker logs "$name" 2>&1 | tail -20
exit $status
