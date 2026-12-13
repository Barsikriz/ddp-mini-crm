#include "analytics_repo.h"

#define EXPORT_CTE                                                             \
  "WITH rows AS ("                                                             \
  "SELECT h.stage_id, "                                                        \
  "h.lead_id, "                                                                \
  "h.stage, "                                                                  \
  "EXTRACT(EPOCH FROM "                                                        \
  "(h.left_at-h.entered_at)"                                                   \
  ") AS duration, "                                                            \
  "k.source "                                                                  \
  "FROM lead_stages h "                                                        \
  "JOIN kanban_leads k "                                                       \
  "ON k.lead_id=h.lead_id "                                                    \
  "WHERE ($1::text IS NULL OR k.source=$1) "                                   \
  "AND ($2::text IS NULL OR strpos(k.owner,$2)>0) "                            \
  "AND ($3::date IS NULL OR k.created_at::date >= $3) "                        \
  "AND ($4::date IS NULL OR k.created_at::date <= $4)"                         \
  ") "

PGresult *analytics_export(db_t *db, const char *source, const char *manager,
                           const char *from, const char *to, int as_json) {
  const char *params[] = {source, manager, from, to};

  const char *sql = as_json ? EXPORT_CTE "SELECT COALESCE("
                                         "json_agg(json_build_object("
                                         "'lead_id',lead_id,"
                                         "'stage',stage,"
                                         "'duration',duration,"
                                         "'source',source"
                                         ") ORDER BY stage_id),"
                                         "'[]'::json"
                                         ")::text FROM rows"

                            : EXPORT_CTE "SELECT lead_id,stage,duration,source "
                                         "FROM rows ORDER BY stage_id";

  return PQexecParams(db->conn, sql, 4, NULL, params, NULL, NULL, 0);
}

#undef EXPORT_CTE

PGresult *analytics_funnel(db_t *db, const char *source, const char *manager,
                           const char *from, const char *to) {
  const char *params[] = {source, manager, from, to};

  return PQexecParams(db->conn,

                      "WITH filtered AS ("
                      "SELECT lead_id, current_stage "
                      "FROM kanban_leads "
                      "WHERE ($1::text IS NULL OR source=$1) "
                      "AND ($2::text IS NULL OR strpos(owner,$2)>0) "
                      "AND ($3::date IS NULL OR created_at::date >= $3) "
                      "AND ($4::date IS NULL OR created_at::date <= $4)"
                      "), "

                      "current_counts AS ("
                      "SELECT current_stage AS stage, "
                      "COUNT(*) AS n "
                      "FROM filtered "
                      "GROUP BY current_stage"
                      "), "

                      "visits AS ("
                      "SELECT h.lead_id, h.stage, "
                      "SUM(EXTRACT(EPOCH FROM "
                      "(h.left_at-h.entered_at)"
                      ")) / 3600 AS total_hours "
                      "FROM lead_stages h "
                      "JOIN filtered f ON f.lead_id=h.lead_id "
                      "GROUP BY h.lead_id, h.stage"
                      "), "

                      "history_counts AS ("
                      "SELECT stage, "
                      "COUNT(*) AS reached, "
                      "AVG(total_hours) AS avg_hours "
                      "FROM visits "
                      "GROUP BY stage"
                      "), "

                      "stats AS ("
                      "SELECT s.code AS stage, s.position, "
                      "COALESCE(c.n,0) AS count, "
                      "COALESCE(h.reached,0) AS reached_count, "
                      "ROUND(h.avg_hours,2) AS avg_duration_hours "
                      "FROM statuses s "
                      "LEFT JOIN current_counts c ON c.stage=s.code "
                      "LEFT JOIN history_counts h ON h.stage=s.code"
                      "), "

                      "report AS ("
                      "SELECT a.stage, a.position, "
                      "a.count, a.reached_count, "
                      "a.avg_duration_hours, "
                      "CASE "
                      "WHEN a.stage='new' "
                      "AND a.reached_count>0 "
                      "THEN 100.0 "
                      "ELSE ROUND("
                      "100.0*a.reached_count / "
                      "NULLIF(b.reached_count,0),2"
                      ") "
                      "END AS conversion_percent "
                      "FROM stats a "
                      "LEFT JOIN stats b ON b.stage=("
                      "CASE a.stage "
                      "WHEN 'qualified' THEN 'new' "
                      "WHEN 'proposal' THEN 'qualified' "
                      "WHEN 'won' THEN 'proposal' "
                      "WHEN 'lost' THEN 'proposal' "
                      "END"
                      ")"
                      ") "

                      "SELECT COALESCE("
                      "json_agg(r ORDER BY r.position,r.stage),"
                      "'[]'::json"
                      ")::text "
                      "FROM report r",

                      4, NULL, params, NULL, NULL, 0);
}

PGresult *analytics_sources(db_t *db, const char *source, const char *manager,
                            const char *from, const char *to) {
  const char *params[] = {source, manager, from, to};

  return PQexecParams(db->conn,

                      "WITH filtered AS ("
                      "SELECT lead_id, source "
                      "FROM kanban_leads "
                      "WHERE ($1::text IS NULL OR source=$1) "
                      "AND ($2::text IS NULL OR strpos(owner,$2)>0) "
                      "AND ($3::date IS NULL OR created_at::date >= $3) "
                      "AND ($4::date IS NULL OR created_at::date <= $4)"
                      "), "

                      "stats AS ("
                      "SELECT s.code AS source, "
                      "s.name, "
                      "COUNT(DISTINCT f.lead_id) AS total, "

                      "COUNT(DISTINCT h.lead_id) "
                      "FILTER (WHERE h.stage='qualified') "
                      "AS qualified, "

                      "COUNT(DISTINCT h.lead_id) "
                      "FILTER (WHERE h.stage='proposal') "
                      "AS proposal, "

                      "COUNT(DISTINCT h.lead_id) "
                      "FILTER (WHERE h.stage='won') "
                      "AS won, "

                      "COUNT(DISTINCT h.lead_id) "
                      "FILTER (WHERE h.stage='lost') "
                      "AS lost "

                      "FROM sources s "
                      "LEFT JOIN filtered f ON f.source=s.code "
                      "LEFT JOIN lead_stages h ON h.lead_id=f.lead_id "
                      "WHERE ($1::text IS NULL OR s.code=$1) "
                      "GROUP BY s.code,s.name"
                      "), "

                      "report AS ("
                      "SELECT *, "
                      "ROUND(100.0*won/NULLIF(total,0),2) "
                      "AS conversion_percent "
                      "FROM stats"
                      ") "

                      "SELECT COALESCE("
                      "json_agg(r ORDER BY r.source),"
                      "'[]'::json"
                      ")::text "
                      "FROM report r",

                      4, NULL, params, NULL, NULL, 0);
}

PGresult *analytics_snapshot(db_t *db) {
  return PQexec(db->conn,

                "SELECT "
                "l.lead_id, "
                "l.name, "

                "to_char("
                "l.created_at AT TIME ZONE 'UTC',"
                "'YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"'"
                ") AS created_at, "

                "l.source_code AS source, "
                "l.owner_id, "
                "m.name AS owner, "
                "l.current_stage, "
                "h.stage_id, "
                "h.stage, "

                "to_char("
                "h.entered_at AT TIME ZONE 'UTC',"
                "'YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"'"
                ") AS entered_at, "

                "to_char("
                "h.left_at AT TIME ZONE 'UTC',"
                "'YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"'"
                ") AS left_at, "

                "h.changed_by, "
                "h.reason "

                "FROM leads l "
                "JOIN lead_stages h "
                "ON h.lead_id=l.lead_id "
                "LEFT JOIN managers m "
                "ON m.manager_id=l.owner_id "
                "ORDER BY l.lead_id,h.stage_id");
}
