BEGIN;
INSERT INTO sources (code,name) VALUES
    ('site','Сайт'), ('call','Звонок'), ('ads','Реклама')
ON CONFLICT DO NOTHING;
INSERT INTO managers (name)
SELECT n FROM (VALUES ('Терешин М.'),('Галкин А.'),('Захаров А.')) AS v(n)
WHERE NOT EXISTS (SELECT 1 FROM managers m WHERE m.name = v.n);
WITH demo(name, source, owner) AS (
    VALUES ('Демо: ООО Альфа','site','Терешин М.'),
           ('Демо: ИП Петров','call','Галкин А.'),
           ('Демо: ООО Вектор','ads','Захаров А.')
), inserted AS (
    INSERT INTO leads (name, source_code, current_stage, owner_id)
    SELECT d.name, d.source, 'new',
           (SELECT min(manager_id) FROM managers WHERE name = d.owner)
    FROM demo d
    WHERE NOT EXISTS (SELECT 1 FROM leads l WHERE l.name = d.name)
    RETURNING lead_id, created_at
)
INSERT INTO lead_stages (lead_id, stage, entered_at, changed_by, reason)
SELECT lead_id, 'new', created_at, 'seed', 'Demo lead' FROM inserted;
COMMIT;
