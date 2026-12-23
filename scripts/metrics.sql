-- Product metrics M-01..M-04 (PRD 5) from analytics_events (FR-24). Read-only:
--   docker compose exec -T postgres psql -U vdaily -d vdaily < scripts/metrics.sql
-- `sample` is the denominator. M-05 needs an expert to mark up saved entries.
WITH first_contact AS (
    SELECT user_id, min(occurred_at) AS since FROM analytics_events WHERE kind = 'first_contact' GROUP BY user_id
), saved AS (
    SELECT user_id, draft_item_id, occurred_at, local_date FROM analytics_events WHERE kind = 'item_saved'
), m01 AS (
    -- Users whose first 24 hours are over.
    SELECT count(*) AS total,
           count(*) FILTER (WHERE EXISTS (SELECT 1 FROM saved s WHERE s.user_id = f.user_id
                                          AND s.occurred_at < f.since + INTERVAL '24 hours')) AS good
    FROM first_contact f WHERE f.since < now() - INTERVAL '24 hours'
), m02 AS (
    -- Users whose first week is over and who saved something in it.
    SELECT f.user_id, count(DISTINCT s.local_date) AS days
    FROM first_contact f JOIN saved s ON s.user_id = f.user_id AND s.occurred_at < f.since + INTERVAL '7 days'
    WHERE f.since < now() - INTERVAL '7 days' GROUP BY f.user_id
), m03 AS (
    -- Cancelled and abandoned proposals stay in the denominator.
    SELECT count(*) AS total,
           count(*) FILTER (WHERE EXISTS (SELECT 1 FROM saved s WHERE s.draft_item_id = p.draft_item_id)
                            AND NOT EXISTS (SELECT 1 FROM analytics_events e WHERE e.kind = 'item_edited'
                                            AND e.draft_item_id = p.draft_item_id)) AS good
    FROM analytics_events p WHERE p.kind = 'item_proposed'
), m04 AS (
    SELECT count(*) AS total,
           count(*) FILTER (WHERE NOT EXISTS (SELECT 1 FROM entries e
                                              WHERE e.draft_item_id = c.draft_item_id)) AS lost
    FROM analytics_events c WHERE c.kind = 'item_confirmed'
)
SELECT 'M-01' AS metric, 'первая запись за 24 часа, %' AS name, '>= 60' AS target,
       round(100.0 * good / nullif(total, 0), 1) AS value, total AS sample FROM m01
UNION ALL
SELECT 'M-02', 'активных дней за первую неделю', '>= 4', round(avg(days), 1), count(*) FROM m02
UNION ALL
SELECT 'M-03', 'сохранено без исправлений, %', '>= 80', round(100.0 * good / nullif(total, 0), 1), total FROM m03
UNION ALL
SELECT 'M-04', 'подтверждено, но не сохранено, %', '<= 0.5', round(100.0 * lost / nullif(total, 0), 1), total FROM m04
ORDER BY metric;
