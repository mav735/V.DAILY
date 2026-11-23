# AGENTS.md

Conventions for humans and AI agents working in this repo. Be brief in comments, docs and plans.

Never mention your identity in commits, comments or PRs, and never add a Co-Authored-By trailer.

## Workflow

- `main` is always deployable. Every logical piece of work lands through its own branch and pull request.
- Branch names: `feat/<topic>`, `fix/<topic>`, `chore/<topic>`, `docs/<topic>`.
- Commit messages follow Conventional Commits (`feat(backend): ...`).
- Do not break a paragraph across several lines in Markdown.

## Backend (Drogon)

The backend is Drogon v1.9.13, C++20. Read the framework docs before using a feature: wiki `https://github.com/drogonframework/drogon/wiki` and the source at the pinned tag (`DROGON_VERSION` in `docker/dockerfiles/backend.Dockerfile`). When the docs and this file disagree, the docs win.

- Controllers are `HttpController<T>` with `METHOD_LIST_BEGIN/END`; handlers are `drogon::Task<HttpResponsePtr>` coroutines.
- No `co_await` inside a ternary and no temporaries built inside a `co_await` full-expression: hoist them into named locals first (GCC destroys them twice).
- Layers go one way: controllers -> services -> repositories. Controllers never hold SQL, services never touch HTTP types. See `docs/architecture.md`.
- The backend never calls `api.telegram.org`. Only the tgbot talks to Telegram; anything the backend has to send (reminders) is queued in Postgres and drained by the bot through `/v1/internal/*`.
- `/v1/app/*` handlers take the user only from `MiniAppAuthFilter::telegramId(req)`, never from the URL or body (NFR-08).
- Every SQL statement lives in a class under `backend/src/repositories/` named `<Domain>Repository`. Controllers and services never call `execSqlCoro` directly.
- Repository methods take the owner (`user_id`) and never look a row up by its id alone (NFR-08).

## Database

- Migrations are golang-migrate pairs `migrations/backend/NNNNNN_name.up.sql` / `.down.sql`. Never edit a migration that reached `main`; add a new one.
- Category codes, statuses and other enums are `TEXT` + `CHECK`, kept in sync with `backend/src/domain/` and `docs/api/openapi.yaml`.
- Every schema change extends `backend/tests/sql/schema_test.sql` and must pass `scripts/test-migrations.sh`.
- Requirements are traced by ID: mention the `FR-xx` / `NFR-xx` from `docs/2.2_VDAILY_SRS.pdf` in the header comment of the code that implements it.
