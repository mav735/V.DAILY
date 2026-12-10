# Архитектура V.DAILY (MVP)

Задача плана D01 «Спроектировать архитектуру и API». Основание: PRD v1.0, SRS v1.1 (FR-01…FR-27, NFR-01…NFR-12), User Stories v1.0. Контракт API — [`api/openapi.yaml`](api/openapi.yaml).

## Компоненты

```mermaid
flowchart LR
    U[Пользователь Telegram]
    TG[Telegram Bot API]
    subgraph vdaily[V.DAILY]
        BOT[tgbot<br/>Drogon, long polling]
        API[backend<br/>Drogon REST API]
        DB[(PostgreSQL)]
        MA[Mini App<br/>статический SPA]
    end
    STT[Распознавание речи]
    LLM[Извлечение записей<br/>LLM]

    U <--> TG
    TG <--> BOT
    BOT -- "/v1/internal/*<br/>X-Internal-Token" --> API
    U -- "открывает в Telegram" --> MA
    MA -- "/v1/app/*<br/>Authorization: tma initData" --> API
    API --> DB
    API --> STT
    API --> LLM
```

| Компонент | Ответственность | Чего не делает |
| --- | --- | --- |
| `tgbot` | Единственный, кто говорит с Telegram: принимает текст и голос, скачивает голосовые файлы, показывает карточки черновика с кнопками «Подтвердить / Исправить / Отмена», задаёт уточняющие вопросы, рассылает напоминания из очереди. Тексты сообщений и клавиатур лежат в ресурсах, не в коде. | Не ходит в БД и к AI-провайдерам. Не принимает решений о смысле сообщения. |
| `backend` | Вся бизнес-логика: лимит 1000 символов, распознавание речи, извлечение и классификация записей, черновики, подтверждение, хранение, напоминания, аналитические события, API для Mini App. | Никогда не вызывает `api.telegram.org`: токен бота нужен ему только как ключ HMAC для проверки initData. |
| Mini App | Экраны «Сегодня», «Календарь», «Финансы» (FR-21…FR-23). Отдаётся статикой с HTTPS-хоста. | Не создаёт записи: ввод идёт только через бота (SRS 1.2). |
| PostgreSQL | Пользователи, черновики, записи пяти категорий, очередь напоминаний, аналитические события. Схема — задача D02. | — |
| STT, LLM | Внешние провайдеры за интерфейсами `SpeechToText` и `EntryExtractor` в backend. Конкретная технология не зафиксирована (SRS A-02), подменяется без изменения API. | — |

Почему так. Бот остаётся тонким транспортом: всё, что меняется при доработке качества (промпты, провайдеры, правила полей), живёт в одном сервисе и тестируется без Telegram. Такой же раздел сделан в opal-vpn: backend не держит токен для отправки сообщений, бот опрашивает внутренний API.

## Основной поток

```mermaid
sequenceDiagram
    actor U as Пользователь
    participant B as tgbot
    participant A as backend
    participant X as STT / LLM
    participant D as PostgreSQL

    U->>B: голосовое или текст
    alt голос
        B->>A: POST /v1/internal/drafts/voice (ogg)
        A->>X: распознать речь
        X-->>A: расшифровка
    else текст
        B->>A: POST /v1/internal/drafts {text}
    end
    A->>A: проверка лимита 1000 символов (FR-27)
    A->>X: выделить и классифицировать записи
    X-->>A: предложенные записи
    A->>D: draft + draft_items (status = proposed)
    A-->>B: черновик: записи, категории, поля, вопросы
    B-->>U: карточки + кнопки
    opt исправление / уточнение
        U->>B: правка или ответ
        B->>A: PATCH .../items/{id} или POST .../clarify
    end
    U->>B: «Подтвердить»
    B->>A: POST /v1/internal/drafts/{id}/confirm
    A->>D: одна транзакция: entries + reminders, draft = saved
    A-->>B: сохранено N записей
    B-->>U: «Сохранено»
```

## Статусы черновика

Повторяют SRS 2.5: `received → proposed → (clarifying) → confirmed → saved`, ветки `cancelled` и `failed`.

```mermaid
stateDiagram-v2
    [*] --> received
    received --> proposed: записи выделены
    received --> clarifying: не хватает обязательного поля / часового пояса
    received --> failed: ошибка STT или LLM, лимит
    clarifying --> proposed: ответ пользователя
    proposed --> proposed: исправление поля
    proposed --> saved: confirm (одна транзакция)
    proposed --> cancelled: cancel
    clarifying --> cancelled: cancel
    saved --> [*]
    cancelled --> [*]
    failed --> [*]
```

Правила:

- До `confirm` ни одна запись не попадает в таблицы записей (FR-08, US-08 AC-02).
- `confirm` идемпотентен (FR-12): переход разрешён только из `proposed` условным `UPDATE ... WHERE status = 'proposed'`, а у каждой записи уникальная ссылка на свой `draft_item`. Повтор возвращает тот же результат без новых строк.
- Бот не придумывает значения (FR-10): если обязательное поле пусто или неоднозначно, черновик уходит в `clarifying` с вопросом.
- Черновик без решения пользователя истекает и чистится фоновой задачей; это не ошибка сохранения и не входит в M-04.

## API

Два контура с разной аутентификацией. Полный контракт с телами запросов — в [`api/openapi.yaml`](api/openapi.yaml).

| Контур | Клиент | Аутентификация | Маршруты |
| --- | --- | --- | --- |
| `/v1/internal/*` | tgbot | `X-Internal-Token` = `INTERNAL_API_SECRET`, сравнение за постоянное время | users/start, users/{tg_id}/timezone, drafts, drafts/voice, drafts/{id}, items, clarify, confirm, cancel, reminders/due, reminders/{id}/sent |
| `/v1/app/*` | Mini App | `Authorization: tma <initData>`; подпись HMAC-SHA256 по алгоритму Telegram и свежесть `auth_date` (NFR-09) | me, me/timezone, today, calendar, expenses |
| `/health`, `/v1/health` | мониторинг, docker | нет | проверка живости (NFR-04) |

Пользователь Mini App берётся только из проверенного initData, никогда из URL или тела запроса: так закрывается подмена идентификатора (NFR-08). Ошибки во всех маршрутах имеют вид `{"code": "...", "message": "..."}`.

## Слои backend

```
backend/src/
  main.cc            загрузка конфига, обработчик исключений, CORS и security-заголовки
  config/            AppConfig: настройки и секреты из переменных окружения
  controllers/       HTTP: разбор запроса, вызов сервиса, сборка ответа
  filters/           InternalAuthFilter, MiniAppAuthFilter
  auth/              проверка initData Telegram
  services/          бизнес-логика: черновики, подтверждение, напоминания (I03, I05…I11)
  repositories/      весь SQL, по классу на таблицу или понятие (D02, I03)
  domain/            категории, статусы, поля записей (D02)
  utils/             общие помощники ответа
```

Зависимости идут только вниз: controllers → services → repositories. Контроллеры не пишут SQL, сервисы не знают про HTTP.

## Нефункциональные требования в архитектуре

| NFR | Решение |
| --- | --- |
| NFR-01, NFR-02 время ответа | Обработка асинхронная на корутинах Drogon; вызовы STT и LLM с таймаутом. Бот сразу показывает «Обрабатываю…», чтобы ожидание не выглядело зависанием. Замер — от приёма запроса backend до ответа с черновиком. |
| NFR-03 открытие Mini App | Один запрос `/v1/app/today` на экран, индексы по `(user_id, дата)`. |
| NFR-04 доступность | `/v1/health` для docker HEALTHCHECK и внешнего мониторинга каждые 5 минут. |
| NFR-05 сохранность | Подтверждение — одна транзакция; успех боту возвращается только после коммита. |
| NFR-08, NFR-09 | MiniAppAuthFilter, все запросы фильтруются по `user_id` из initData. |
| NFR-10 TLS | TLS завершается на обратном прокси (TLS ≥ 1.2); backend отдаёт HSTS, когда запрос пришёл по HTTPS. |
| FR-24 аналитика | Таблица событий без текста сообщений; ссылки на draft и draft_item позволяют посчитать M-01…M-04. |

## Ограничения и защита данных

| Мера | Где |
| --- | --- |
| Лимит 1000 символов для текста и расшифровки (FR-27): считаются символы Unicode с пробелами, ничего не обрезается; превышение — 422 `MESSAGE_TOO_LONG` / `TRANSCRIPT_TOO_LONG` до создания черновика | `domain/MessageLimit`, `InternalDraftsController` |
| Не больше `DRAFTS_PER_MINUTE` (20) новых сообщений и `MINIAPP_REQUESTS_PER_MINUTE` (120) запросов Mini App в минуту на пользователя Telegram, иначе 429 `RATE_LIMITED` | `utils/RateLimiter`, в памяти процесса |
| Ошибки всегда `{"code","message"}` (кроме 413 на слишком большое тело: его Drogon отдаёт сам и закрывает соединение); детали исключений — только в логе, тексты сообщений пользователей в лог не пишутся | `main.cc`, `utils/ErrorResponse.h` |
| `INTERNAL_API_SECRET` короче 24 символов — backend не стартует; пустой — internal API выключен (503) | `config/AppConfig` |
| `Cache-Control: no-store` на всех ответах, нет заголовка `Server`, `nosniff`, HSTS за HTTPS-прокси | `main.cc` |
| initData длиннее 8 КБ отклоняется без проверки подписи | `MiniAppAuthFilter` |
| Неподтверждённые черновики удаляются через час после `expires_at` (каждые `DRAFT_PURGE_INTERVAL_SECONDS`, 600): текст, который пользователь не сохранил, не хранится | `DraftService::purgeExpired` |
| Ответ «сохранено» уходит только после COMMIT (NFR-05) | `repositories/Commit.h` |
| Бот отвечает только в личных чатах и не отвечает другим ботам; токен бота и тексты пользователей не логируются | `tgbot/` |

## Развёртывание

Docker Compose на одном хосте: `backend`, `tgbot`, `postgres`, одноразовый `migrate` (golang-migrate, файлы `migrations/backend/NNNNNN_name.{up,down}.sql`) и обратный прокси с TLS, который отдаёт статику Mini App и проксирует `/v1/app/*`. Секреты (`INTERNAL_API_SECRET`, `TELEGRAM_BOT_TOKEN`, ключи STT/LLM, пароль БД) — только из окружения.

## Открытые решения

Повторяют SRS 7.1, архитектура их не закрывает, но оставляет место:

- D-01 выбор часового пояса и трактовка «в три» — поле `users.timezone`, вопрос через `clarifying`.
- D-03 правило КБЖУ без веса порции — признак «порция оценочная» в записи о питании.
- D-04 «свободный бюджет» на экране «Сегодня» — не в MVP, пока нет методики.
- D-05 обязательность категории расхода — справочник категорий, при отсутствии — уточнение.
- Выбор провайдеров STT и LLM — отдельное решение до задачи I04 / I05.
