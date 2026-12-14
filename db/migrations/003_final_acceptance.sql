BEGIN;
ALTER TABLE import_log ADD COLUMN IF NOT EXISTS status TEXT NOT NULL DEFAULT 'accepted';
ALTER TABLE import_log ADD COLUMN IF NOT EXISTS error_message TEXT;
CREATE OR REPLACE VIEW kanban_leads AS
SELECT l.lead_id, l.name,
       to_char(l.created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD') AS created_at,
       to_char(h.entered_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS.MS"Z"') AS entered_at,
       l.source_code AS source, l.current_stage,
       COALESCE(m.name, 'Без менеджера') AS owner,
       l.owner_id::text AS owner_id
FROM leads l
JOIN lead_stages h ON h.lead_id = l.lead_id AND h.left_at IS NULL
LEFT JOIN managers m ON m.manager_id = l.owner_id;
COMMIT;
