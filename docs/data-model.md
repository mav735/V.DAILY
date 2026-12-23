# Модель данных V.DAILY (MVP)

Задача плана D02 «Спроектировать модель данных». Схема — [`migrations/backend/000001_init.up.sql`](../migrations/backend/000001_init.up.sql), её инварианты проверяет [`backend/tests/sql/schema_test.sql`](../backend/tests/sql/schema_test.sql) (`scripts/test-migrations.sh`).

## Схема

```mermaid
erDiagram
    users ||--o{ drafts : "отправляет"
    drafts ||--|{ draft_items : "предлагает"
    users ||--o{ entries : "владеет"
    draft_items |o--o| entries : "сохранено как"
    entries ||--o| calendar_events : "calendar"
    entries ||--o| expenses : "finance"
    entries ||--o| meals : "food"
    entries ||--o| tasks : "task"
    entries ||--o| journal_notes : "journal"
    expense_categories ||--o{ expenses : ""
    calendar_events ||--o{ reminders : ""
    users ||--o{ analytics_events : ""

    users { uuid id PK; bigint tg_id UK; text timezone "IANA, null = спросить" }
    drafts { uuid id PK; text source "text|voice"; text status; text input_text "<= 1000"; jsonb question; jsonb followups; timestamptz expires_at }
    draft_items { uuid id PK; smallint position; text proposed_category; jsonb proposed_fields; text category; jsonb fields; text_arr missing; bool edited "generated" }
    entries { uuid id PK; text category; uuid draft_item_id UK; date entry_date }
    calendar_events { uuid entry_id PK; text title; time event_time; text timezone }
    expenses { uuid entry_id PK; bigint amount_minor "> 0, копейки"; char currency "RUB"; text expense_category FK }
    meals { uuid entry_id PK; text description; text meal_type; numeric kcal; bool portion_assumed }
    tasks { uuid entry_id PK; text text; time due_time; timestamptz done_at }
    journal_notes { uuid entry_id PK; text text }
    reminders { uuid id PK; timestamptz remind_at; text status }
    analytics_events { bigint id PK; text kind; uuid draft_item_id; date local_date }
```

## Решения

**Черновик отдельно от записей.** Сообщение превращается в `drafts` + `draft_items`; в `entries` ничего не попадает до подтверждения (FR-08). Отмена (FR-09) меняет только статус черновика. Неподтверждённый черновик истекает через 24 часа (`expires_at`), ещё через час фоновая задача backend удаляет его вместе с текстом.

**Предложение и правка хранятся рядом.** У `draft_items` две пары колонок: `proposed_category/proposed_fields` — что предложила система, `category/fields` — что сейчас после правок пользователя (FR-07). Колонка `edited` вычисляется самой БД, из неё напрямую считается M-03.

**Одна запись — две строки.** Общие поля (владелец, категория, дата, ссылка на предложение) лежат в `entries`, поля категории — в своей таблице. Составной внешний ключ `(entry_id, category)` не даёт привязать к записи деталь чужой категории. Так «Сегодня» (FR-21) — один запрос по индексу `(user_id, entry_date)`, а у каждой категории свои типы и проверки.

**Дата записи одна.** `entries.entry_date` — локальный день пользователя: дата встречи, траты, еды, срок задачи или связанная дата заметки. Без даты могут быть только задача и заметка (FR-16, FR-19), это проверяет `entries_date_required`.

**Без дублей при повторном подтверждении (FR-12).** `entries.draft_item_id` уникален: второй раз сохранить одно предложение нельзя даже при гонке двух запросов. Сервис дополнительно переводит черновик условным `UPDATE ... WHERE status = 'proposed'`.

**Время и часовой пояс (FR-13, FR-25).** `users.timezone` пуст, пока пользователь его не выбрал; тогда относительная дата требует уточнения. Событие хранит дату, время и пояс, в котором они сказаны, а напоминание — абсолютный момент `remind_at` (FR-14: «за час до 15:00» = 14:00 по поясу пользователя).

**Напоминания — очередь (FR-14).** `reminders.status`: `pending` → `claimed` (отдано боту) → `sent` или `failed`. `attempts` и `claimed_at` задают паузу перед повтором. Подробно — [`architecture.md`](architecture.md#напоминания).

**Деньги (FR-15, A-05).** Сумма в копейках `BIGINT > 0`, валюта только `RUB`. Категория расхода обязательна и берётся из справочника `expense_categories`; список — заготовка, пока открыт вопрос D-05.

**КБЖУ (FR-18, D-03).** Четыре значения либо все есть, либо все пусты (`meals_nutrition_all_or_none`); `portion_assumed` отмечает, что порция оценочная.

**Ответы и правки (FR-07, FR-10, миграция 000002).** `drafts.followups` — массив ответов на вопросы и правок после «Исправить»: `{"kind": "answer" | "correction", "question", "answer"}`. Модель читает сообщение вместе с ними, и записи черновика заменяются по позиции, так что запись на том же месте сохраняет id. Живут столько же, сколько `input_text`, и удаляются вместе с неподтверждённым черновиком.

**Лимит 1000 символов (FR-27).** Проверяется в сервисе до создания черновика; `CHECK (char_length(input_text) <= 1000)` — страховка на уровне БД.

**Аналитика без текста (FR-24).** `analytics_events` содержит только виды событий, идентификаторы, категорию, источник и локальный день. Внешних ключей на черновики нет, чтобы события переживали очистку черновиков. Событие каждого вида пишется для записи один раз (уникальный индекс, миграция 000003), поэтому повторное нажатие ничего не добавляет.

`item_confirmed` пишется отдельно, до транзакции сохранения: если сохранение сорвётся, событие останется, и потеря будет видна в M-04. Остальные события записей пишутся вместе с самим изменением. `draft_failed` — сбой распознавания или разбора; отказ из-за длины текста событием не считается. Метрики считает [`scripts/metrics.sql`](../scripts/metrics.sql).

| Метрика | Из чего считается |
| --- | --- |
| M-01 первая запись за 24 ч | `first_contact` и первое `item_saved` пользователя |
| M-02 активные дни | различные `local_date` у `item_saved` за первые 7 суток |
| M-03 без исправлений | `item_saved` без `item_edited` / все `item_proposed` (отменённые в знаменателе) |
| M-04 потерянные | `item_confirmed`, для которых нет строки в `entries` с тем же `draft_item_id` |
| M-05 существенные ошибки | экспертная разметка по `draft_item_id` |

## Соответствие SRS 2.4

| Категория | Обязательно | Необязательно | Где |
| --- | --- | --- | --- |
| Календарь | название, дата | время, описание, напоминание | `calendar_events`, `entries.entry_date`, `reminders` |
| Финансы | сумма > 0 | описание, категория (если не выведена — уточнение) | `expenses` |
| Питание | описание блюда | тип приёма, количество, КБЖУ | `meals` |
| Задачи | текст | дата и время срока | `tasks`, `entries.entry_date` |
| Дневник | текст | связанная дата | `journal_notes`, `entries.entry_date` |

## Изоляция пользователей (NFR-08)

Каждая запись, черновик и событие принадлежат `users.id`. Репозитории фильтруют по `user_id`, полученному из проверенного initData или из `tg_id` бота, и никогда не ищут запись только по её `id`. Удаление пользователя каскадно удаляет все его данные.
