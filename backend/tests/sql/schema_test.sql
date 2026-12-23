-- Schema invariants of migrations/backend (all migrations applied).
-- Run inside one transaction that is rolled back:
--   psql -v ON_ERROR_STOP=1 -f backend/tests/sql/schema_test.sql
-- Every block either asserts a value or expects a specific violation.

BEGIN;

CREATE FUNCTION pg_temp.expect_violation(stmt TEXT, what TEXT) RETURNS void AS $$
BEGIN
    BEGIN
        EXECUTE stmt;
    EXCEPTION
        WHEN check_violation OR foreign_key_violation OR unique_violation OR not_null_violation THEN
            RAISE NOTICE 'ok: % rejected', what;
            RETURN;
    END;
    RAISE EXCEPTION 'FAIL: % was accepted', what;
END;
$$ LANGUAGE plpgsql;

INSERT INTO users (id, tg_id, first_name, timezone)
VALUES ('00000000-0000-0000-0000-00000000000a', 1001, 'A', 'Europe/Moscow'),
       ('00000000-0000-0000-0000-00000000000b', 1002, 'B', NULL);

-- Draft of the PRD scenario: four proposals (FR-04).
INSERT INTO drafts (id, user_id, source, status, input_text)
VALUES ('00000000-0000-0000-0000-0000000000d1', '00000000-0000-0000-0000-00000000000a', 'text', 'proposed',
        'Завтра в три встреча с Андреем, на обед борщ, не забыть оплатить интернет, потратил 500 на такси');

INSERT INTO draft_items (id, draft_id, position, proposed_category, proposed_fields, category, fields) VALUES
    ('00000000-0000-0000-0000-0000000000a1', '00000000-0000-0000-0000-0000000000d1', 0, 'calendar',
     '{"title":"Встреча с Андреем","date":"2026-10-13","time":"15:00"}', 'calendar',
     '{"title":"Встреча с Андреем","date":"2026-10-13","time":"15:00"}'),
    ('00000000-0000-0000-0000-0000000000a2', '00000000-0000-0000-0000-0000000000d1', 1, 'food',
     '{"description":"борщ","meal_type":"lunch"}', 'food', '{"description":"борщ","meal_type":"lunch"}'),
    ('00000000-0000-0000-0000-0000000000a3', '00000000-0000-0000-0000-0000000000d1', 2, 'task',
     '{"text":"Оплатить интернет"}', 'task', '{"text":"Оплатить интернет"}'),
    ('00000000-0000-0000-0000-0000000000a4', '00000000-0000-0000-0000-0000000000d1', 3, 'finance',
     '{"amount_minor":55000,"category":"transport"}', 'finance', '{"amount_minor":55000,"category":"transport"}');

-- FR-07 / M-03: an edit flips the generated `edited` flag, the proposal stays.
UPDATE draft_items SET fields = '{"amount_minor":50000,"category":"transport"}'
WHERE id = '00000000-0000-0000-0000-0000000000a4';
DO $$ BEGIN
    IF (SELECT count(*) FROM draft_items WHERE draft_id = '00000000-0000-0000-0000-0000000000d1' AND edited) <> 1 THEN
        RAISE EXCEPTION 'FAIL: exactly one item must be edited';
    END IF;
    IF (SELECT proposed_fields->>'amount_minor' FROM draft_items WHERE id = '00000000-0000-0000-0000-0000000000a4') <> '55000' THEN
        RAISE EXCEPTION 'FAIL: proposal must keep the original amount';
    END IF;
END $$;

-- 000002: follow-ups start empty and must stay a JSON array.
DO $$ BEGIN
    IF (SELECT followups FROM drafts WHERE id = '00000000-0000-0000-0000-0000000000d1') <> '[]'::jsonb THEN
        RAISE EXCEPTION 'FAIL: a new draft must have no follow-ups';
    END IF;
END $$;
SELECT pg_temp.expect_violation(
    $$UPDATE drafts SET followups = '{"kind":"answer"}' WHERE id = '00000000-0000-0000-0000-0000000000d1'$$,
    'followups that are not an array');

-- Confirm: entries + details.
INSERT INTO entries (id, user_id, category, draft_item_id, entry_date) VALUES
    ('00000000-0000-0000-0000-0000000000e1', '00000000-0000-0000-0000-00000000000a', 'calendar', '00000000-0000-0000-0000-0000000000a1', '2026-10-13'),
    ('00000000-0000-0000-0000-0000000000e2', '00000000-0000-0000-0000-00000000000a', 'food',     '00000000-0000-0000-0000-0000000000a2', '2026-10-12'),
    ('00000000-0000-0000-0000-0000000000e3', '00000000-0000-0000-0000-00000000000a', 'task',     '00000000-0000-0000-0000-0000000000a3', NULL),
    ('00000000-0000-0000-0000-0000000000e4', '00000000-0000-0000-0000-00000000000a', 'finance',  '00000000-0000-0000-0000-0000000000a4', '2026-10-12');
INSERT INTO calendar_events (entry_id, title, event_time, timezone)
VALUES ('00000000-0000-0000-0000-0000000000e1', 'Встреча с Андреем', '15:00', 'Europe/Moscow');
INSERT INTO meals (entry_id, description, meal_type, kcal, protein_g, fat_g, carbs_g, portion_assumed)
VALUES ('00000000-0000-0000-0000-0000000000e2', 'борщ', 'lunch', 250, 10, 9, 30, true);
INSERT INTO tasks (entry_id, text) VALUES ('00000000-0000-0000-0000-0000000000e3', 'Оплатить интернет');
INSERT INTO expenses (entry_id, amount_minor, expense_category)
VALUES ('00000000-0000-0000-0000-0000000000e4', 50000, 'transport');
UPDATE drafts SET status = 'saved', decided_at = now() WHERE id = '00000000-0000-0000-0000-0000000000d1';

-- FR-14: reminder one hour before.
INSERT INTO reminders (entry_id, remind_at)
VALUES ('00000000-0000-0000-0000-0000000000e1', '2026-10-13 14:00 Europe/Moscow');

-- FR-12: the same proposal cannot be saved twice.
SELECT pg_temp.expect_violation(
    $q$INSERT INTO entries (user_id, category, draft_item_id, entry_date)
       VALUES ('00000000-0000-0000-0000-00000000000a', 'calendar', '00000000-0000-0000-0000-0000000000a1', '2026-10-13')$q$,
    'second entry from one draft item');

-- A detail row must match its entry's category.
SELECT pg_temp.expect_violation(
    $q$INSERT INTO tasks (entry_id, text) VALUES ('00000000-0000-0000-0000-0000000000e4', 'x')$q$,
    'task detail on a finance entry');

-- Dated categories need a date; undated task is fine (FR-16).
SELECT pg_temp.expect_violation(
    $q$INSERT INTO entries (user_id, category) VALUES ('00000000-0000-0000-0000-00000000000a', 'finance')$q$,
    'finance entry without date');

-- FR-15, SRS A-05: positive amount, RUB only, known category.
INSERT INTO entries (id, user_id, category, entry_date)
VALUES ('00000000-0000-0000-0000-0000000000e5', '00000000-0000-0000-0000-00000000000a', 'finance', '2026-10-12');
SELECT pg_temp.expect_violation(
    $q$INSERT INTO expenses (entry_id, amount_minor, expense_category) VALUES ('00000000-0000-0000-0000-0000000000e5', 0, 'transport')$q$,
    'zero amount');
SELECT pg_temp.expect_violation(
    $q$INSERT INTO expenses (entry_id, amount_minor, currency, expense_category) VALUES ('00000000-0000-0000-0000-0000000000e5', 100, 'USD', 'transport')$q$,
    'non-RUB currency');
SELECT pg_temp.expect_violation(
    $q$INSERT INTO expenses (entry_id, amount_minor, expense_category) VALUES ('00000000-0000-0000-0000-0000000000e5', 100, 'yachts')$q$,
    'unknown expense category');

-- FR-18: all four nutrition values or none.
INSERT INTO entries (id, user_id, category, entry_date)
VALUES ('00000000-0000-0000-0000-0000000000e6', '00000000-0000-0000-0000-00000000000a', 'food', '2026-10-12');
SELECT pg_temp.expect_violation(
    $q$INSERT INTO meals (entry_id, description, kcal) VALUES ('00000000-0000-0000-0000-0000000000e6', 'суп', 100)$q$,
    'partial nutrition');

-- FR-05: only five categories.
SELECT pg_temp.expect_violation(
    $q$INSERT INTO entries (user_id, category, entry_date) VALUES ('00000000-0000-0000-0000-00000000000a', 'shopping', '2026-10-12')$q$,
    'sixth category');

-- FR-27: input over 1000 characters.
SELECT pg_temp.expect_violation(
    $q$INSERT INTO drafts (user_id, source, input_text) VALUES ('00000000-0000-0000-0000-00000000000a', 'text', repeat('я', 1001))$q$,
    '1001-character input');
INSERT INTO drafts (user_id, source, input_text) VALUES ('00000000-0000-0000-0000-00000000000a', 'text', repeat('я', 1000));

-- Status invariants.
SELECT pg_temp.expect_violation(
    $q$INSERT INTO drafts (user_id, source, status) VALUES ('00000000-0000-0000-0000-00000000000a', 'text', 'saved')$q$,
    'saved draft without decided_at');
SELECT pg_temp.expect_violation(
    $q$INSERT INTO drafts (user_id, source, status, question) VALUES ('00000000-0000-0000-0000-00000000000a', 'text', 'proposed', '{"field":"amount"}')$q$,
    'question outside clarifying');
SELECT pg_temp.expect_violation(
    $q$INSERT INTO drafts (user_id, source, status) VALUES ('00000000-0000-0000-0000-00000000000a', 'text', 'failed')$q$,
    'failed draft without failure_code');

-- FR-24: analytics has no column for message text.
DO $$ BEGIN
    IF EXISTS (SELECT 1 FROM information_schema.columns
               WHERE table_name = 'analytics_events' AND data_type IN ('text', 'jsonb')
                 AND column_name NOT IN ('kind', 'category', 'source')) THEN
        RAISE EXCEPTION 'FAIL: analytics_events must not carry free text';
    END IF;
END $$;

-- FR-24: an event of each kind once per proposed entry; others may repeat.
INSERT INTO analytics_events (user_id, kind, draft_item_id) VALUES
    ('00000000-0000-0000-0000-00000000000a', 'item_confirmed', '00000000-0000-0000-0000-0000000000a1'),
    ('00000000-0000-0000-0000-00000000000a', 'item_saved', '00000000-0000-0000-0000-0000000000a1'),
    ('00000000-0000-0000-0000-00000000000a', 'draft_failed', NULL),
    ('00000000-0000-0000-0000-00000000000a', 'draft_failed', NULL);
SELECT pg_temp.expect_violation(
    $q$INSERT INTO analytics_events (user_id, kind, draft_item_id)
       VALUES ('00000000-0000-0000-0000-00000000000a', 'item_saved', '00000000-0000-0000-0000-0000000000a1')$q$,
    'second item_saved event for one entry');

-- FR-21 / NFR-08: "Today" of user A sees exactly A's dated entries of that day.
DO $$ BEGIN
    IF (SELECT count(*) FROM entries e JOIN users u ON u.id = e.user_id
        WHERE u.tg_id = 1001 AND e.entry_date = '2026-10-12') <> 4 THEN
        RAISE EXCEPTION 'FAIL: today view of user A';
    END IF;
    IF (SELECT count(*) FROM entries e JOIN users u ON u.id = e.user_id WHERE u.tg_id = 1002) <> 0 THEN
        RAISE EXCEPTION 'FAIL: user B must have no entries';
    END IF;
END $$;

-- Cascade: deleting a user removes everything of theirs.
DELETE FROM users WHERE tg_id = 1001;
DO $$ BEGIN
    IF (SELECT count(*) FROM entries) + (SELECT count(*) FROM calendar_events) + (SELECT count(*) FROM reminders)
       + (SELECT count(*) FROM drafts) + (SELECT count(*) FROM draft_items) <> 0 THEN
        RAISE EXCEPTION 'FAIL: user delete must cascade';
    END IF;
END $$;

\echo 'schema_test: all checks passed'
ROLLBACK;
