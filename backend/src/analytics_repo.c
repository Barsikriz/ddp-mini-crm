#include "analytics_repo.h"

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
