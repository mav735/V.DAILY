#!/usr/bin/env bash
# Applies migrations up, down and up again on a throwaway Postgres, then runs
# backend/tests/sql/schema_test.sql. Needs only docker.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
name="vdaily-migrations-test-$$"
net="$name"
db_url="postgres://vdaily:vdaily@$name:5432/vdaily?sslmode=disable"

cleanup() { docker rm -f "$name" >/dev/null 2>&1 || true; docker network rm "$net" >/dev/null 2>&1 || true; }
trap cleanup EXIT

docker network create "$net" >/dev/null
docker run -d --name "$name" --network "$net" \
    -e POSTGRES_DB=vdaily -e POSTGRES_USER=vdaily -e POSTGRES_PASSWORD=vdaily postgres:17-alpine >/dev/null
for _ in $(seq 60); do
    docker exec "$name" pg_isready -U vdaily -d vdaily >/dev/null 2>&1 && break
    sleep 1
done

migrate() {
    docker run --rm --network "$net" -v "$root/migrations/backend:/migrations:ro" \
        migrate/migrate:v4.17.0 -path=/migrations -database="$db_url" "$@"
}

migrate up
migrate down -all
migrate up

docker exec -i "$name" psql -v ON_ERROR_STOP=1 -q -o /dev/null -U vdaily -d vdaily < "$root/backend/tests/sql/schema_test.sql"
