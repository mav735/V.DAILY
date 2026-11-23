# V.DAILY

Персональный AI-ассистент в Telegram: голосом или текстом пользователь описывает дела, встречи, траты, еду и мысли, а V.DAILY раскладывает их по пяти разделам — календарь, финансы, питание, задачи, дневник. Просмотр — в Telegram Mini App (экраны «Сегодня», «Календарь», «Финансы»).

Требования и план лежат в [`docs/`](docs): OnePager, PRD, SRS, User Stories, RTM и диаграмма Ганта.

## Структура

| Путь | Что там |
| --- | --- |
| `backend/` | REST API на Drogon (C++20) |
| `backend/tests/unit/` | Юнит-тесты (Drogon test framework) |
| `migrations/backend/` | Миграции PostgreSQL (golang-migrate) |
| `scripts/` | Служебные скрипты |
| `docker/dockerfiles/` | Dockerfile сервисов |
| `docs/` | Продуктовая документация и план проекта |
| `docs/architecture.md` | Компоненты, потоки, статусы черновика |
| `docs/api/openapi.yaml` | Контракт API |
| `docs/data-model.md` | Модель данных |

## Запуск

```bash
cp .env.example .env              # заполнить секреты
docker compose up --build -d      # postgres -> migrate -> backend
curl http://127.0.0.1:8080/v1/health   # {"database":"ok","status":"ok"}
```

Переменные окружения backend: `DB_HOST`, `DB_PORT`, `DB_NAME`, `DB_USER`, `DB_PASSWORD`, `DB_CONNECTIONS`, `INTERNAL_API_SECRET` (доступ бота к `/v1/internal/*`), `TELEGRAM_BOT_TOKEN` (только проверка initData Mini App), `CORS_ALLOWED_ORIGINS`, `MINIAPP_AUTH_MAX_AGE_SECONDS`.

Тесты:

```bash
docker build -f docker/dockerfiles/backend-unit.Dockerfile -t vdaily-backend-unit . && docker run --rm vdaily-backend-unit
scripts/test-migrations.sh        # up -> down -> up и проверки схемы
```

Первая сборка компилирует Drogon из исходников (несколько минут), дальше слой берётся из кеша.
