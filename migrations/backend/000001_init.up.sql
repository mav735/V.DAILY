-- V.DAILY initial schema (plan task D02). See docs/data-model.md.
-- Category codes: calendar, finance, food, task, journal (FR-05).

-- =========================================================
-- Users
-- =========================================================

CREATE TABLE users (
    id            UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    tg_id         BIGINT NOT NULL UNIQUE CHECK (tg_id > 0),
    tg_username   TEXT,
    first_name    TEXT,
    language_code TEXT,
    -- IANA zone name; NULL until the user picks one, relative dates then
    -- require a clarification (FR-25).
    timezone      TEXT,
    created_at    TIMESTAMPTZ NOT NULL DEFAULT now(),
    updated_at    TIMESTAMPTZ NOT NULL DEFAULT now()
);

-- =========================================================
-- Drafts: one incoming message and its proposed entries.
-- Nothing reaches the entry tables before confirm (FR-08).
-- =========================================================

CREATE TABLE drafts (
    id                 UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    user_id            UUID NOT NULL REFERENCES users (id) ON DELETE CASCADE,
    source             TEXT NOT NULL CHECK (source IN ('text', 'voice')),
    status             TEXT NOT NULL DEFAULT 'received'
                       CHECK (status IN ('received', 'proposed', 'clarifying', 'saved', 'cancelled', 'failed')),
    -- Message text or voice transcript; over-limit input never creates a draft (FR-27).
    input_text         TEXT CHECK (char_length(input_text) <= 1000),
    voice_duration_sec INTEGER CHECK (voice_duration_sec >= 0),
    -- Open clarification question while status = 'clarifying' (FR-10).
    question           JSONB,
    failure_code       TEXT,
    created_at         TIMESTAMPTZ NOT NULL DEFAULT now(),
    updated_at         TIMESTAMPTZ NOT NULL DEFAULT now(),
    -- Set exactly when the user decided: saved or cancelled.
    decided_at         TIMESTAMPTZ,
    -- An undecided draft is dropped after this moment.
    expires_at         TIMESTAMPTZ NOT NULL DEFAULT now() + INTERVAL '24 hours',
    CONSTRAINT drafts_decided_at_matches_status
        CHECK ((status IN ('saved', 'cancelled')) = (decided_at IS NOT NULL)),
    CONSTRAINT drafts_question_only_when_clarifying
        CHECK (question IS NULL OR status = 'clarifying'),
    CONSTRAINT drafts_failure_code_only_when_failed
        CHECK ((status = 'failed') = (failure_code IS NOT NULL))
);

CREATE INDEX drafts_user_created_idx ON drafts (user_id, created_at DESC);
CREATE INDEX drafts_open_expires_idx ON drafts (expires_at)
    WHERE status IN ('received', 'proposed', 'clarifying');

CREATE TABLE draft_items (
    id                UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    draft_id          UUID NOT NULL REFERENCES drafts (id) ON DELETE CASCADE,
    position          SMALLINT NOT NULL CHECK (position >= 0),
    -- What the system proposed, kept unchanged for M-03.
    proposed_category TEXT NOT NULL CHECK (proposed_category IN ('calendar', 'finance', 'food', 'task', 'journal')),
    proposed_fields   JSONB NOT NULL CHECK (jsonb_typeof(proposed_fields) = 'object'),
    -- Current values after the user's edits (FR-07).
    category          TEXT NOT NULL CHECK (category IN ('calendar', 'finance', 'food', 'task', 'journal')),
    fields            JSONB NOT NULL CHECK (jsonb_typeof(fields) = 'object'),
    -- Required fields still missing; non-empty blocks confirm (FR-10).
    missing           TEXT[] NOT NULL DEFAULT '{}',
    edited            BOOLEAN GENERATED ALWAYS AS
                      (category <> proposed_category OR fields <> proposed_fields) STORED,
    UNIQUE (draft_id, position)
);

-- =========================================================
-- Entries: confirmed records. One row in `entries` plus one row in the
-- detail table of its category (class-table inheritance). The composite
-- foreign key (entry_id, category) makes a detail row of the wrong
-- category impossible.
-- =========================================================

CREATE TABLE entries (
    id            UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    user_id       UUID NOT NULL REFERENCES users (id) ON DELETE CASCADE,
    category      TEXT NOT NULL CHECK (category IN ('calendar', 'finance', 'food', 'task', 'journal')),
    -- The proposal this entry was saved from. UNIQUE: a repeated confirm
    -- cannot save the same proposal twice (FR-12).
    draft_item_id UUID UNIQUE REFERENCES draft_items (id) ON DELETE SET NULL,
    -- The user's local day the entry belongs to: event date, expense date,
    -- meal date, task due date, note's related date. Drives "Today" (FR-21).
    entry_date    DATE,
    created_at    TIMESTAMPTZ NOT NULL DEFAULT now(),
    updated_at    TIMESTAMPTZ NOT NULL DEFAULT now(),
    UNIQUE (id, category),
    -- Only a task without a deadline or a free note may have no date (FR-16, FR-19).
    CONSTRAINT entries_date_required
        CHECK (category IN ('task', 'journal') OR entry_date IS NOT NULL)
);

CREATE INDEX entries_user_date_idx ON entries (user_id, entry_date, category);
CREATE INDEX entries_user_created_idx ON entries (user_id, created_at DESC);

-- FR-13, FR-22. Date is entries.entry_date.
CREATE TABLE calendar_events (
    entry_id    UUID PRIMARY KEY,
    category    TEXT NOT NULL DEFAULT 'calendar' CHECK (category = 'calendar'),
    title       TEXT NOT NULL CHECK (title <> ''),
    event_time  TIME,
    -- Zone the date and time were said in; with them gives the instant.
    timezone    TEXT NOT NULL,
    description TEXT,
    FOREIGN KEY (entry_id, category) REFERENCES entries (id, category) ON DELETE CASCADE
);

-- Expense categories (D-05 is open: the list is a seed, not final).
CREATE TABLE expense_categories (
    code     TEXT PRIMARY KEY,
    title    TEXT NOT NULL,
    position SMALLINT NOT NULL
);

INSERT INTO expense_categories (code, title, position) VALUES
    ('transport',     'Транспорт',          1),
    ('food',          'Питание',            2),
    ('groceries',     'Продукты',           3),
    ('home',          'Дом и связь',        4),
    ('health',        'Здоровье',           5),
    ('shopping',      'Покупки',            6),
    ('entertainment', 'Развлечения',        7),
    ('subscriptions', 'Подписки',           8),
    ('other',         'Другое',             9);

-- FR-15, FR-23. Amount in kopecks; RUB only in MVP (SRS A-05). Date is entries.entry_date.
CREATE TABLE expenses (
    entry_id         UUID PRIMARY KEY,
    category         TEXT NOT NULL DEFAULT 'finance' CHECK (category = 'finance'),
    amount_minor     BIGINT NOT NULL CHECK (amount_minor > 0),
    currency         CHAR(3) NOT NULL DEFAULT 'RUB' CHECK (currency = 'RUB'),
    expense_category TEXT NOT NULL REFERENCES expense_categories (code),
    description      TEXT,
    FOREIGN KEY (entry_id, category) REFERENCES entries (id, category) ON DELETE CASCADE
);

-- FR-17, FR-18. Nutrition values are approximate estimates, all four or none.
CREATE TABLE meals (
    entry_id        UUID PRIMARY KEY,
    category        TEXT NOT NULL DEFAULT 'food' CHECK (category = 'food'),
    description     TEXT NOT NULL CHECK (description <> ''),
    meal_type       TEXT CHECK (meal_type IN ('breakfast', 'lunch', 'dinner', 'snack')),
    quantity        TEXT,
    kcal            NUMERIC(7, 1) CHECK (kcal >= 0),
    protein_g       NUMERIC(6, 1) CHECK (protein_g >= 0),
    fat_g           NUMERIC(6, 1) CHECK (fat_g >= 0),
    carbs_g         NUMERIC(6, 1) CHECK (carbs_g >= 0),
    -- The portion size was assumed, not said by the user.
    portion_assumed BOOLEAN NOT NULL DEFAULT false,
    CONSTRAINT meals_nutrition_all_or_none CHECK (
        (kcal IS NULL AND protein_g IS NULL AND fat_g IS NULL AND carbs_g IS NULL) OR
        (kcal IS NOT NULL AND protein_g IS NOT NULL AND fat_g IS NOT NULL AND carbs_g IS NOT NULL)
    ),
    FOREIGN KEY (entry_id, category) REFERENCES entries (id, category) ON DELETE CASCADE
);

-- FR-16. Due date is entries.entry_date, NULL for a task without a deadline.
CREATE TABLE tasks (
    entry_id UUID PRIMARY KEY,
    category TEXT NOT NULL DEFAULT 'task' CHECK (category = 'task'),
    text     TEXT NOT NULL CHECK (text <> ''),
    due_time TIME,
    done_at  TIMESTAMPTZ,
    FOREIGN KEY (entry_id, category) REFERENCES entries (id, category) ON DELETE CASCADE
);

-- FR-19. Related date, if any, is entries.entry_date.
CREATE TABLE journal_notes (
    entry_id UUID PRIMARY KEY,
    category TEXT NOT NULL DEFAULT 'journal' CHECK (category = 'journal'),
    text     TEXT NOT NULL CHECK (text <> ''),
    FOREIGN KEY (entry_id, category) REFERENCES entries (id, category) ON DELETE CASCADE
);

-- =========================================================
-- Reminders (FR-14): a queue the tgbot drains via /v1/internal/reminders.
-- Created only when the user asked for one.
-- =========================================================

CREATE TABLE reminders (
    id         UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    entry_id   UUID NOT NULL REFERENCES calendar_events (entry_id) ON DELETE CASCADE,
    remind_at  TIMESTAMPTZ NOT NULL,
    status     TEXT NOT NULL DEFAULT 'pending' CHECK (status IN ('pending', 'claimed', 'sent', 'failed')),
    attempts   SMALLINT NOT NULL DEFAULT 0 CHECK (attempts >= 0),
    claimed_at TIMESTAMPTZ,
    sent_at    TIMESTAMPTZ,
    created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
    CONSTRAINT reminders_sent_at_matches_status CHECK ((status = 'sent') = (sent_at IS NOT NULL))
);

CREATE INDEX reminders_due_idx ON reminders (remind_at) WHERE status IN ('pending', 'claimed');

-- =========================================================
-- Product analytics (FR-24, M-01..M-04). Never holds message text.
-- No foreign keys to drafts or entries: events outlive purged drafts.
-- =========================================================

CREATE TABLE analytics_events (
    id            BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    user_id       UUID NOT NULL REFERENCES users (id) ON DELETE CASCADE,
    kind          TEXT NOT NULL CHECK (kind IN (
                      'first_contact',   -- first /start (M-01 denominator)
                      'item_proposed',   -- one per proposed entry (M-03 denominator)
                      'item_edited',     -- user changed a proposal (M-03)
                      'item_confirmed',  -- user pressed confirm (M-04 denominator)
                      'item_saved',      -- entry committed (M-01, M-02, M-04)
                      'item_cancelled',  -- proposal dropped (stays in M-03 denominator)
                      'draft_failed'     -- STT / extraction / limit failure
                  )),
    draft_id      UUID,
    draft_item_id UUID,
    entry_id      UUID,
    category      TEXT CHECK (category IN ('calendar', 'finance', 'food', 'task', 'journal')),
    source        TEXT CHECK (source IN ('text', 'voice')),
    occurred_at   TIMESTAMPTZ NOT NULL DEFAULT now(),
    -- The user's local day, for "active days" (M-02).
    local_date    DATE
);

CREATE INDEX analytics_events_user_time_idx ON analytics_events (user_id, occurred_at);
CREATE INDEX analytics_events_kind_time_idx ON analytics_events (kind, occurred_at);
