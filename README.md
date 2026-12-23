# V.DAILY

Персональный AI-ассистент в Telegram: голосом или текстом пользователь описывает дела, встречи, траты, еду и мысли, а V.DAILY раскладывает их по пяти разделам — календарь, финансы, питание, задачи, дневник. Просмотр — в Telegram Mini App (экраны «Сегодня», «Календарь», «Финансы»).

Требования и план лежат в [`docs/`](docs): OnePager, PRD, SRS, User Stories, RTM и диаграмма Ганта.

## Структура

| Путь | Что там |
| --- | --- |
| `backend/` | REST API на Drogon (C++20) |
| `tgbot/` | Telegram-бот на Drogon: long polling, единственный, кто говорит с Telegram |
| `tgbot/resources/` | Все тексты бота и список часовых поясов |
| `stt/` | Сервис распознавания речи (Python, GigaAM v4) и его тесты |
| `backend/tests/unit/` | Юнит-тесты (Drogon test framework) |
| `backend/tests/api/` | API-тесты и e2e-тесты бота на живом стеке (Python, stdlib) |
| `.github/workflows/` | CI |
| `migrations/backend/` | Миграции PostgreSQL (golang-migrate) |
| `scripts/` | Служебные скрипты |
| `docker/dockerfiles/` | Dockerfile сервисов |
| `docs/` | Продуктовая документация и план проекта |
| `architecture/` | Рабочий лист по архитектуре: C4, контракт метода, модель данных, ADR |
| `docs/architecture.md` | Компоненты, потоки, статусы черновика |
| `docs/api/openapi.yaml` | Контракт API |
| `docs/data-model.md` | Модель данных |
| `docs/user-flow.md` | Пользовательский сценарий и карта экранов |
| `docs/design/figma/` | Макеты бота и Mini App |

## Архитектура

Бот — тонкий транспорт: он говорит с Telegram и показывает карточки, но ничего не решает. Вся логика живёт в backend: лимиты, распознавание речи, разбор на записи, черновики, сохранение. Модели речи и языка стоят за интерфейсами, поэтому их можно заменить, не трогая конвейер. Подробно — в [`docs/architecture.md`](docs/architecture.md), контракт API — в [`docs/api/openapi.yaml`](docs/api/openapi.yaml), схема БД — в [`docs/data-model.md`](docs/data-model.md), сценарии и экраны — в [`docs/user-flow.md`](docs/user-flow.md).

```mermaid
flowchart LR
    U(["Пользователь"])
    TG["Telegram Bot API"]

    subgraph compose["Docker Compose"]
        BOT["tgbot<br/>C++ Drogon, long polling"]
        API["backend<br/>C++ Drogon, REST API"]
        STT["stt<br/>GigaAM v4 на CPU"]
        DB[("PostgreSQL")]
        MIG["migrate<br/>golang-migrate, один раз"]
    end

    subgraph host["хост sancock"]
        RELAY["relay socat<br/>172.17.0.1:18082"]
        LLM["basalt: Qwen4<br/>127.0.0.1:8082, GPU"]
    end

    MA["Mini App<br/>пока только макеты"]

    U <--> TG
    TG <-- "getUpdates, sendMessage" --> BOT
    BOT -- "/v1/internal/*<br/>X-Internal-Token" --> API
    API -- "POST /v1/transcribe, ogg" --> STT
    API -- "/v1/chat/completions<br/>JSON-схема" --> RELAY --> LLM
    API --> DB
    MIG --> DB
    U -.-> MA
    MA -. "/v1/app/*<br/>initData Telegram" .-> API
```

| Компонент | Что делает |
| --- | --- |
| `tgbot` | Единственный, кто говорит с Telegram. Принимает текст и голосовые, скачивает аудио, показывает черновик с кнопками «Сохранить», «Исправить», «Отменить». Состояния диалога не хранит: id черновика лежит в кнопке, а чем считать следующее сообщение, решает backend. Тексты — в `tgbot/resources/`. |
| `backend` | Бизнес-логика и два API: `/v1/internal/*` для бота (общий секрет) и `/v1/app/*` для Mini App (подпись initData). Никогда не ходит в `api.telegram.org`. |
| `stt` | Распознавание речи: GigaAM v4 в отдельном контейнере на Python, наружу порт не открыт, аудио не хранит. |
| LLM | Любой OpenAI-совместимый API. Для демо — локальная Qwen4 на видеокарте sancock, контейнер ходит к ней через relay на docker-мосту. |
| PostgreSQL | Пользователи, черновики, записи пяти категорий, напоминания, аналитические события без текстов. |

### Путь сообщения

Ни одна запись не попадает в разделы, пока пользователь не нажал «Сохранить» (FR-08).

```mermaid
sequenceDiagram
    actor U as Пользователь
    participant B as tgbot
    participant A as backend
    participant S as stt
    participant L as LLM
    participant D as PostgreSQL

    U->>B: текст или голосовое
    B->>A: POST /drafts или /drafts/voice
    opt голосовое
        A->>S: аудио
        S-->>A: текст
    end
    A->>A: лимит 1000 символов, лимит частоты
    A->>L: промпт + сообщение
    L-->>A: записи по JSON-схеме
    A->>A: проверка каждого поля
    A->>D: черновик и его записи
    A-->>B: черновик
    B-->>U: карточка с кнопками
    opt вопрос модели или «Исправить»
        U->>B: ответ или правка словами
        B->>A: POST /drafts
        A->>L: сообщение + все ответы
        A->>D: записи черновика заменены
        B-->>U: обновлённая карточка
    end
    U->>B: «Сохранить»
    B->>A: POST /drafts/{id}/confirm
    A->>D: одна транзакция: записи и напоминания
    B-->>U: «Сохранил: …»
```

Модель одним вызовом делит сообщение на записи, назначает каждой категорию (событие, трата, еда, задача, заметка) и заполняет поля. Даты она не вычисляет, а берёт из таблицы «дата — день недели» в промпте. Ответу модели backend не доверяет: каждое поле проходит те же проверки, что и правка пользователя, а неверное значение отбрасывается. Если пропало обязательное поле, бот задаёт вопрос, и следующее сообщение пользователя становится ответом.

### Черновик

```mermaid
stateDiagram-v2
    [*] --> proposed: записи выделены
    [*] --> clarifying: не хватает поля
    [*] --> failed: модель не ответила
    clarifying --> proposed: ответ
    proposed --> clarifying: «Исправить»
    clarifying --> clarifying: правка или ответ
    proposed --> saved: «Сохранить»
    clarifying --> saved: «Сохранить как есть»
    proposed --> cancelled: «Отменить»
    clarifying --> cancelled: «Отменить» или «убери всё»
    saved --> [*]
    cancelled --> [*]
    failed --> [*]
```

Сохранение идемпотентно: повторное нажатие не создаёт дублей. Несохранённые черновики истекают и удаляются вместе с текстом сообщения.

### Слои backend

```mermaid
flowchart TB
    F["filters<br/>InternalAuthFilter, MiniAppAuthFilter"] --> C["controllers<br/>разбор запроса, ответ"]
    C --> SV["services<br/>Intake, Draft, Entries, Reminder, User"]
    SV --> R["repositories<br/>весь SQL"]
    SV --> CL["clients<br/>SpeechToText, EntryExtractor"]
    SV --> DM["domain<br/>категории, статусы, поля, промпт"]
    R --> PG[("PostgreSQL")]
    CL --> EXT["stt, LLM"]
```

Зависимости идут только вниз: контроллеры не пишут SQL, сервисы не знают про HTTP, каждый запрос к БД берёт владельца (`user_id`) и не ищет строку только по id (NFR-08).

### Что готово

| Задача | Что | Состояние |
| --- | --- | --- |
| D01, D02 | Архитектура, контракт API, модель данных и миграции | готово |
| I01 | CI, тестовый стек, окружения | готово |
| I02 | Бот: `/start`, часовой пояс, приём сообщений | готово |
| I03 | Черновики, хранение записей, чтение для Mini App | готово |
| I12 | Лимит 1000 символов, формат ошибок, базовая защита | готово |
| I04 | Распознавание речи (`stt`) | готово |
| I05, I06 | Разбор на записи и категории моделью | готово |
| I11 | Кнопки, ответы на вопросы, исправление словами | готово |
| I07 | Напоминания о событиях: бот присылает их в срок | готово |
| I08, I09, I10 | Поля, проверки и карточки расходов, питания с КБЖУ, задач и заметок | готово |
| I13 | События аналитики и метрики M-01…M-04 | готово |
| — | Mini App: API готов, фронтенда нет, макеты в [`docs/design/figma/`](docs/design/figma) | не начато |

## Запуск

```bash
cp .env.example .env              # заполнить секреты
docker compose up --build -d      # postgres -> migrate -> backend, stt
curl http://127.0.0.1:8080/v1/health   # {"database":"ok","status":"ok"}
```

Переменные окружения backend: `DB_HOST`, `DB_PORT`, `DB_NAME`, `DB_USER`, `DB_PASSWORD`, `DB_CONNECTIONS`, `INTERNAL_API_SECRET` (доступ бота к `/v1/internal/*`), `TELEGRAM_BOT_TOKEN` (только проверка initData Mini App), `CORS_ALLOWED_ORIGINS`, `MINIAPP_AUTH_MAX_AGE_SECONDS`.

Распознавание речи — контейнер `stt` (GigaAM v4 на CPU, образ около 3,4 ГБ с весами модели; первая сборка скачивает PyTorch и веса). Ему нужны 2 ядра и до 3 ГБ памяти. Настройки: `STT_THREADS` (2) и `STT_CPUS` (2) — сколько ядер отдать модели, `STT_MAX_SECONDS` (180) — самое длинное голосовое; у backend `STT_TIMEOUT_SECONDS` (15). Без `stt` текстовые сообщения работают, голосовые получают «не получилось обработать».

Языковая модель разбирает сообщения на записи. Backend ходит в любой OpenAI-совместимый API: `LLM_URL` (до `/v1` включительно), `LLM_MODEL`, `LLM_API_KEY` (пусто — без ключа), `LLM_TIMEOUT_SECONDS` (10), `LLM_THINKING` (`off`, `on` или пусто — не передавать). По умолчанию это локальная Qwen4 на sancock: сервер basalt слушает только `127.0.0.1:8082`, поэтому контейнер ходит к нему через relay на docker-мосту `172.17.0.1:18082`. После перезагрузки sancock relay нужно поднять заново:

```bash
tmux new -d -s llm-relay "socat -d TCP-LISTEN:18082,bind=172.17.0.1,reuseaddr,fork TCP:127.0.0.1:8082 2>&1 | tee ~/logs/llm-relay.log"
```

Без модели сообщения получают «не получилось обработать», черновики не создаются.

Бот запускается профилем: `docker compose --profile bot up --build -d`. Его переменные: `TELEGRAM_BOT_TOKEN`, `INTERNAL_API_SECRET` (те же, что у backend), `MINIAPP_URL` (HTTPS-адрес Mini App, пусто — без кнопки «Открыть V.DAILY»), необязательные `GETUPDATES_TIMEOUT_SECONDS` (50), `MAX_VOICE_BYTES` (1500000), `REMINDER_POLL_SECONDS` (15) — как часто проверять наступившие напоминания, `TELEGRAM_API_URL` (подменяется в тестах), `LOG_LEVEL`.

Проверить весь путь в Telegram:

1. Создать бота у @BotFather и взять токен.
2. `cp .env.example .env`, вписать `TELEGRAM_BOT_TOKEN`, `INTERNAL_API_SECRET` (`openssl rand -hex 32`) и пароль базы.
3. Поднять relay к модели (выше) и стек: `docker compose --profile bot up --build -d`.
4. В Telegram написать боту `/start`, выбрать часовой пояс и отправить, например, «Завтра в три встреча с Андреем, на обед борщ, потратил 500 на такси». Бот покажет записи с кнопками «Сохранить», «Исправить», «Отменить». На «Исправить» он ждёт правку словами: «не 500, а 550». Если бот задал вопрос, следующее сообщение — ответ на него.

`INTERNAL_API_SECRET` — не короче 24 символов (`openssl rand -hex 32`), иначе backend не стартует.

Необязательные для backend: `DB_CONNECTIONS` (4), `MINIAPP_AUTH_MAX_AGE_SECONDS` (86400), `LOG_LEVEL` (`INFO`; также `TRACE`, `DEBUG`, `WARN`, `ERROR`), `DRAFTS_PER_MINUTE` (20) и `MINIAPP_REQUESTS_PER_MINUTE` (120) — лимиты на пользователя, 0 выключает, `DRAFT_PURGE_INTERVAL_SECONDS` (600) — как часто удалять истёкшие черновики. Ограничения и меры защиты — в [`docs/architecture.md`](docs/architecture.md#ограничения-и-защита-данных).

Метрики продукта M-01…M-04 из PRD считает один запрос:

```bash
docker compose exec -T postgres psql -U vdaily -d vdaily < scripts/metrics.sql
```

## Окружения

| Окружение | Как поднимается | Настройки |
| --- | --- | --- |
| Локальное | `docker compose up --build -d` | `.env` по образцу `.env.example` |
| Тестовое | `scripts/test-api.sh` — одноразовый compose-проект со своей БД, удаляется после прогона | тестовые секреты внутри скрипта |
| CI | GitHub Actions, `.github/workflows/ci.yml`, на каждый PR и push в `main` | те же скрипты, что и локально |

Секреты задаются только переменными окружения, `config.json` их не содержит.

## Тесты

```bash
docker build -f docker/dockerfiles/backend-unit.Dockerfile -t vdaily-backend-unit . && docker run --rm vdaily-backend-unit
scripts/test-migrations.sh        # up -> down -> up и проверки схемы
docker build -f docker/dockerfiles/tgbot-unit.Dockerfile -t vdaily-tgbot-unit . && docker run --rm vdaily-tgbot-unit
scripts/test-api.sh               # API и бот на живом стеке: postgres -> migrate -> backend -> tgbot
scripts/test-stt.sh               # сервис распознавания с настоящей моделью: точность и время на stt/tests/fixtures
scripts/test-llm.sh               # разбор на записи с настоящей моделью: 57 сценариев через backend
```

API-тесты лежат в `backend/tests/api/` и используют только стандартную библиотеку Python 3. Помощники в `vdaily.py`: вызовы `/v1/internal/*` с токеном бота, подписанный initData для `/v1/app/*`, SQL в тестовую БД. Один тест: `scripts/test-api.sh -k health`. Бот в тестах опрашивает фейковый Telegram (`compose.test.yml`, `fake_telegram.py`): тест кладёт в него апдейт и смотрит, какие вызовы Bot API сделал бот. Вместо настоящих моделей в этих тестах работают фейковый STT (`fake_stt.py`) и фейковая LLM (`fake_llm.py`): ответ задаётся содержимым «аудио», например `TEXT:Потратил 500 рублей`, и текстом сообщения, например `LLM:NONE` или `LLM:JSON {...}` с готовым ответом модели. Настоящую модель проверяет `scripts/test-stt.sh`: юнит-тесты HTTP-слоя сервиса, затем контейнер с моделью распознаёт фикстуры (записи из FLEURS и два настоящих голосовых из Telegram), и тест сверяет текст с эталоном и время с бюджетом NFR-02. Настоящую LLM проверяет `scripts/test-llm.sh` (в CI его нет — нужна модель): фразы дневника идут текстовыми сообщениями через backend, и тест сверяет предложенные записи, суммы и даты с ожидаемыми. Его стоит запускать после правки промпта `backend/resources/extract_prompt.txt` или смены модели; другую модель задают `VDAILY_LLM_URL`, `VDAILY_LLM_MODEL`, `VDAILY_LLM_API_KEY`, `VDAILY_LLM_THINKING`.

CI запускает пять задач: юнит-тесты backend, юнит-тесты бота, миграции, API- и e2e-тесты, сервис распознавания с настоящей моделью. Слой с собранным Drogon кешируется в GitHub Actions, полная сборка нужна только при его изменении.

Первая сборка компилирует Drogon из исходников (несколько минут), дальше слой берётся из кеша.

## Дизайн

Макеты бота и Mini App, 18 экранов в SVG для Figma, лежат в [`docs/design/figma/`](docs/design/figma). Как экраны связаны с требованиями, описано в [`docs/user-flow.md`](docs/user-flow.md).

| Проверка черновика | Сохранено | Mini App «Сегодня» | Mini App «Финансы» |
| --- | --- | --- | --- |
| <img src="docs/design/figma/screens/05_bot_review_four_entries.svg" width="200" alt="Карточка черновика с четырьмя записями"> | <img src="docs/design/figma/screens/11_bot_saved.svg" width="200" alt="Бот сообщает, что записи сохранены"> | <img src="docs/design/figma/screens/12_miniapp_today.svg" width="200" alt="Экран «Сегодня» в Mini App"> | <img src="docs/design/figma/screens/14_miniapp_finance.svg" width="200" alt="Экран «Финансы» в Mini App"> |
