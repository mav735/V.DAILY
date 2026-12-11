-- Answers to clarification questions and the user's corrections (FR-07,
-- FR-10), in order: [{"kind": "answer" | "correction", "question": "...",
-- "answer": "..."}]. The model re-reads the message together with them. Same
-- lifetime as input_text: an undecided draft is purged with both.
ALTER TABLE drafts
    ADD COLUMN followups JSONB NOT NULL DEFAULT '[]'::jsonb
        CONSTRAINT drafts_followups_is_array CHECK (jsonb_typeof(followups) = 'array');
