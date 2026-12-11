BEGIN;

-- Keep 001 unchanged: align the old test source code with the frontend.
ALTER TABLE leads DROP CONSTRAINT leads_source_code_fkey;
UPDATE leads SET source_code = 'site' WHERE source_code = 'website';
DELETE FROM sources WHERE code = 'website' AND EXISTS
    (SELECT 1 FROM sources WHERE code = 'site');
UPDATE sources SET code = 'site' WHERE code = 'website';
ALTER TABLE leads ADD CONSTRAINT leads_source_code_fkey
    FOREIGN KEY (source_code) REFERENCES sources(code);

ALTER TABLE leads ADD COLUMN name TEXT;
ALTER TABLE leads ADD CONSTRAINT leads_js_safe_id
    CHECK (lead_id BETWEEN 1 AND 9007199254740991);

-- Initial manual test inserts may have no history yet. Only repair new leads
-- with no history at all; do not invent a history for progressed leads.
INSERT INTO lead_stages (lead_id, stage, entered_at, changed_by, reason)
SELECT l.lead_id, 'new', l.created_at, 'migration', 'Initial test lead'
FROM leads l
WHERE l.current_stage = 'new' AND NOT EXISTS
    (SELECT 1 FROM lead_stages h WHERE h.lead_id = l.lead_id);

CREATE UNIQUE INDEX uq_lead_stages_open
    ON lead_stages(lead_id) WHERE left_at IS NULL;

DO $$
BEGIN
    IF EXISTS (
        SELECT 1 FROM leads l
        LEFT JOIN lead_stages h ON h.lead_id = l.lead_id AND h.left_at IS NULL
        WHERE h.stage_id IS NULL OR h.stage <> l.current_stage
    ) THEN
        RAISE EXCEPTION 'Existing lead history inconsistent: repair before integration';
    END IF;
END $$;

-- A read-only projection of the API contract, not a second data store.
-- Calendar dates are UTC for this MVP; entered_at retains time for the UI.
CREATE VIEW kanban_leads AS
SELECT l.lead_id,
       l.name,
       to_char(l.created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD') AS created_at,
       to_char(h.entered_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS.MS"Z"') AS entered_at,
       l.source_code AS source,
       l.current_stage,
       COALESCE(m.name, 'Без менеджера') AS owner
FROM leads l
JOIN lead_stages h ON h.lead_id = l.lead_id AND h.left_at IS NULL
LEFT JOIN managers m ON m.manager_id = l.owner_id;

COMMIT;
