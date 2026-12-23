-- FR-24: what happens to a proposed entry is counted once, however often the
-- request is repeated (a second tap on «Сохранить», FR-12).
CREATE UNIQUE INDEX analytics_events_item_once_idx ON analytics_events (draft_item_id, kind)
    WHERE draft_item_id IS NOT NULL;
