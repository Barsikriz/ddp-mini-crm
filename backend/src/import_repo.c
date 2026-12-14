#include "import_repo.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char validation_sql[] =
    "WITH ordered AS ("
    "SELECT *, LAG(stage) OVER w AS prev, LEAD(stage) OVER w AS next_stage "
    "FROM imp_history WINDOW w AS (PARTITION BY lead_id ORDER BY ts, seq)"
    "), errors AS ("
    "SELECT 1 AS priority, 'Empty dataset'::text AS detail "
    "WHERE NOT EXISTS (SELECT 1 FROM imp_leads) "
    "UNION ALL SELECT 2, 'Unknown source or invalid ID/date: lead ' || l.lead_id "
    "FROM imp_leads l LEFT JOIN sources s ON s.code=l.source "
    "WHERE s.code IS NULL OR l.lead_id NOT BETWEEN 1 AND 9007199254740991 "
    "OR NOT isfinite(l.created_at) "
    "UNION ALL SELECT 3, 'Missing history: lead ' || l.lead_id "
    "FROM imp_leads l WHERE NOT EXISTS (SELECT 1 FROM imp_history h WHERE h.lead_id=l.lead_id) "
    "UNION ALL SELECT 4, 'Unknown lead or invalid history timestamp: lead ' || h.lead_id "
    "FROM ordered h LEFT JOIN imp_leads l ON l.lead_id=h.lead_id "
    "WHERE l.lead_id IS NULL OR NOT isfinite(h.ts) OR h.ts < l.created_at "
    "UNION ALL SELECT 5, 'Invalid stage sequence: lead ' || lead_id "
    "FROM ordered WHERE NOT ((prev IS NULL AND stage='new') "
    "OR (prev='new' AND stage='qualified') OR (prev='qualified' AND stage='proposal') "
    "OR (prev='proposal' AND stage IN ('won','lost'))) IS TRUE "
    "UNION ALL SELECT 6, 'Final stage mismatch: lead ' || l.lead_id "
    "FROM ordered h JOIN imp_leads l ON l.lead_id=h.lead_id "
    "WHERE h.next_stage IS NULL AND h.stage<>l.stage"
    ") SELECT detail FROM errors ORDER BY priority, detail LIMIT 1";

static int command(PGconn *c, const char *sql) {
  PGresult *r = PQexec(c, sql);

  int ok = r && PQresultStatus(r) == PGRES_COMMAND_OK;

  if (!ok)
    fprintf(stderr, "[IMPORT] %s", PQerrorMessage(c));

  PQclear(r);

  return ok;
}

static int copy_csv(PGconn *c, const char *sql, const char *csv,
                    const char *filename, char detail[IMPORT_DETAIL_CAP]) {
  size_t len = strlen(csv);

  if (len > INT_MAX)
    return 0;

  PGresult *r = PQexec(c, sql);

  if (!r || PQresultStatus(r) != PGRES_COPY_IN) {

    fprintf(stderr, "[COPY] %s", PQerrorMessage(c));

    PQclear(r);
    return 0;
  }

  PQclear(r);

  int sent = PQputCopyData(c, csv, (int)len) == 1;

  if (PQputCopyEnd(c, sent ? NULL : "upload failed") != 1)
    return 0;

  int ok = sent;
  int completed = 0;

  while ((r = PQgetResult(c)) != NULL) {

    if (PQresultStatus(r) != PGRES_COMMAND_OK) {
      fprintf(stderr, "[COPY] %s", PQresultErrorMessage(r));
      const char *state = PQresultErrorField(r, PG_DIAG_SQLSTATE);
      const char *kind = "invalid CSV data";
      if (state && !strcmp(state, "22P04")) kind = "CSV header or column count mismatch";
      else if (state && !strcmp(state, "22007")) kind = "invalid timestamp";
      else if (state && !strcmp(state, "22008")) kind = "timestamp out of range";
      else if (state && !strcmp(state, "23505")) kind = "duplicate ID in file";
      else if (state && !strcmp(state, "23514")) kind = "invalid stage";
      else if (state && !strcmp(state, "23502")) kind = "missing required value";
      else if (state && !strcmp(state, "22P02")) kind = "invalid field type";
      snprintf(detail, IMPORT_DETAIL_CAP, "%s: %s (SQLSTATE %s)",
               filename, kind, state ? state : "unknown");
      ok = 0;
    } else {
      completed = 1;
    }

    PQclear(r);
  }

  return ok && completed;
}
import_status_t import_dataset(db_t *db, const char *leads_csv,
                               const char *history_csv, int *accepted,
                               char detail[IMPORT_DETAIL_CAP]) {
  PGconn *c = db->conn;
  PGresult *r = NULL;

  import_status_t status = IMPORT_ERROR;

  *accepted = 0;
  snprintf(detail, IMPORT_DETAIL_CAP, "Import failed");

  if (!leads_csv || !*leads_csv)
    return IMPORT_INVALID;

  if (!command(c, "BEGIN"))
    return IMPORT_ERROR;

  if (!command(c, "SET LOCAL TIME ZONE 'UTC'"))
    goto fail;

  /*
   * Reserve a unique key based on file contents.
   */

  const char *files[] = {leads_csv, history_csv};

  r = PQexecParams(c,

                   "INSERT INTO import_log(import_key,filename) "
                   "VALUES("
                   "encode(sha256(convert_to($1,'UTF8')),'hex') "
                   "|| ':' || "
                   "COALESCE("
                   "encode(sha256(convert_to($2,'UTF8')),'hex'),"
                   "'none'"
                   "),"
                   "'CSV dataset'"
                   ") "
                   "ON CONFLICT(import_key) DO NOTHING "
                   "RETURNING import_id",

                   2, NULL, files, NULL, NULL, 0);

  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK)
    goto fail;

  if (PQntuples(r) == 0) {

    PQclear(r);
    r = NULL;

    if (!command(c, "COMMIT"))
      goto fail;

    return IMPORT_DUPLICATE;
  }

  char import_id[32];

  snprintf(import_id, sizeof import_id, "%s", PQgetvalue(r, 0, 0));

  PQclear(r);
  r = NULL;

  /*
   * Create temporary staging tables.
   */

  if (!command(c,

               "CREATE TEMP TABLE imp_leads ("
               "lead_id bigint PRIMARY KEY,"
               "source text NOT NULL,"
               "created_at timestamptz NOT NULL,"
               "stage text NOT NULL CHECK (stage IN ("
               "'new','qual','qualified',"
               "'proposal','won','lost'"
               "))"
               ") ON COMMIT DROP"

               ))
    goto fail;

  if (!command(c,

               "CREATE TEMP TABLE imp_history ("
               "seq bigint GENERATED ALWAYS AS IDENTITY,"
               "lead_id bigint NOT NULL,"
               "stage text NOT NULL CHECK (stage IN ("
               "'new','qual','qualified',"
               "'proposal','won','lost'"
               ")),"
               "ts timestamptz NOT NULL"
               ") ON COMMIT DROP"

               ))
    goto fail;

  /*
   * Load CSV into staging tables.
   */

  if (!copy_csv(c,
                "COPY imp_leads FROM STDIN "
                "WITH (FORMAT CSV, HEADER MATCH)",
                leads_csv, "leads.csv", detail)) {
    status = IMPORT_INVALID;
    goto fail;
  }

  if (history_csv) {

    if (!copy_csv(c,
                  "COPY imp_history(lead_id,stage,ts) "
                  "FROM STDIN "
                  "WITH (FORMAT CSV, HEADER MATCH)",
                  history_csv, "lead_stages.csv", detail)) {
      status = IMPORT_INVALID;
      goto fail;
    }

  } else {

    /*
     * A single-file import is allowed for new leads.
     */

    if (!command(c, "INSERT INTO imp_history(lead_id,stage,ts) "
                    "SELECT lead_id,'new',created_at "
                    "FROM imp_leads"))
      goto fail;
  }

  /*
   * Normalize stage codes.
   */

  if (!command(c, "UPDATE imp_leads "
                  "SET stage='qualified' WHERE stage='qual'"))
    goto fail;

  if (!command(c, "UPDATE imp_history "
                  "SET stage='qualified' WHERE stage='qual'"))
    goto fail;

  /*
   * Validate the entire dataset.
   */

  r = PQexec(c, validation_sql);

  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK)
    goto fail;

  if (PQntuples(r) > 0) {
    snprintf(detail, IMPORT_DETAIL_CAP, "%s", PQgetvalue(r, 0, 0));
    status = IMPORT_INVALID;
    goto fail;
  }

  PQclear(r);
  r = NULL;

  /*
   * Prevent overwriting existing leads.
   */

  if (!command(c, "LOCK TABLE leads "
                  "IN SHARE ROW EXCLUSIVE MODE"))
    goto fail;

  r = PQexec(c, "SELECT EXISTS ("
                "SELECT 1 FROM imp_leads i "
                "JOIN leads l ON l.lead_id=i.lead_id"
                ")");

  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK || PQntuples(r) != 1)
    goto fail;

  if (!strcmp(PQgetvalue(r, 0, 0), "t")) {
    status = IMPORT_CONFLICT;
    snprintf(detail, IMPORT_DETAIL_CAP, "Lead ID already exists; existing history is preserved");
    goto fail;
  }

  PQclear(r);
  r = NULL;

  /*
   * Insert leads.
   */

  if (!command(c,

               "INSERT INTO leads("
               "lead_id,name,created_at,"
               "source_code,current_stage"
               ") "
               "SELECT "
               "lead_id,"
               "'Imported lead ' || lead_id,"
               "created_at,"
               "source,"
               "stage "
               "FROM imp_leads"

               ))
    goto fail;

  /*
   * Reconstruct history intervals.
   */

  if (!command(c,

               "INSERT INTO lead_stages("
               "lead_id,stage,entered_at,left_at,"
               "changed_by,reason"
               ") "
               "SELECT "
               "lead_id,stage,ts,"
               "LEAD(ts) OVER ("
               "PARTITION BY lead_id "
               "ORDER BY ts,seq"
               "),"
               "'role:admin',"
               "'CSV import' "
               "FROM imp_history "
               "ORDER BY lead_id,ts,seq"

               ))
    goto fail;

  /*
   * Update import log.
   */

  const char *log_params[] = {import_id};

  r = PQexecParams(c,

                   "UPDATE import_log "
                   "SET accepted_count=("
                   "SELECT COUNT(*) FROM imp_leads"
                   ") "
                   "WHERE import_id=$1::bigint "
                   "RETURNING accepted_count",

                   1, NULL, log_params, NULL, NULL, 0);

  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK || PQntuples(r) != 1)
    goto fail;

  int count = atoi(PQgetvalue(r, 0, 0));

  PQclear(r);
  r = NULL;

  /*
   * Synchronize BIGSERIAL sequence.
   */

  r = PQexec(c,

             "SELECT setval("
             "pg_get_serial_sequence('leads','lead_id'),"
             "GREATEST("
             "(SELECT MAX(lead_id) FROM leads),"
             "(SELECT last_value FROM leads_lead_id_seq)"
             "),"
             "true"
             ")"

  );

  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK)
    goto fail;

  PQclear(r);
  r = NULL;

  if (!command(c, "COMMIT"))
    goto fail;

  *accepted = count;

  return IMPORT_OK;

fail:
  if (status == IMPORT_ERROR)
    fprintf(stderr, "[IMPORT] %s\n", PQerrorMessage(c));

  PQclear(r);

  if (command(c, "ROLLBACK")) {
    /* A separate statement after rollback preserves rejected attempts.
       A failure key never occupies the accepted dataset's fingerprint. */
    const char *params[] = {status == IMPORT_CONFLICT ? "conflict" :
                            status == IMPORT_INVALID ? "rejected" : "error", detail};
    PGresult *log = PQexecParams(c,
        "INSERT INTO import_log(import_key,filename,status,error_message) "
        "VALUES('attempt:' || nextval(pg_get_serial_sequence('import_log','import_id')), "
        "'CSV dataset',$1,$2)", 2, NULL, params, NULL, NULL, 0);
    if (!log || PQresultStatus(log) != PGRES_COMMAND_OK)
      fprintf(stderr, "[IMPORT LOG] %s", PQerrorMessage(c));
    PQclear(log);
  }

  return status;
}
