#include "kanban_repo.h"
#include <stdio.h>
#include <string.h>

PGresult *kanban_list(db_t *db, const char *source, const char *manager,
                      const char *from, const char *to) {
  const char *params[] = {source, manager, from, to};
  return PQexecParams(
      db->conn,
      "SELECT COALESCE(json_agg(k ORDER BY k.lead_id), '[]'::json)::text "
      "FROM kanban_leads k "
      "WHERE ($1::text IS NULL OR k.source = $1) "
      "AND ($2::text IS NULL OR strpos(k.owner, $2) > 0) "
      "AND ($3::date IS NULL OR k.created_at::date >= $3) "
      "AND ($4::date IS NULL OR k.created_at::date <= $4)",
      4, NULL, params, NULL, NULL, 0);
}

PGresult *kanban_get(db_t *db, const char *id) {
  const char *params[] = {id};
  return PQexecParams(db->conn,
      "SELECT row_to_json(k)::text FROM kanban_leads k WHERE lead_id=$1::bigint",
      1, NULL, params, NULL, NULL, 0);
}

static int command(PGconn *c, const char *sql) {
  PGresult *r = PQexec(c, sql);
  int ok = r && PQresultStatus(r) == PGRES_COMMAND_OK;
  if (!ok)
    fprintf(stderr, "[DB] %s", PQerrorMessage(c));
  PQclear(r);
  return ok;
}

static int allowed(const char *old, const char *next) {
  return (!strcmp(old, "new") && !strcmp(next, "qualified")) ||
         (!strcmp(old, "qualified") && !strcmp(next, "proposal")) ||
         (!strcmp(old, "proposal") &&
          (!strcmp(next, "won") || !strcmp(next, "lost")));
}

static int rollback_allowed(const char *old, const char *next) {
  return (!strcmp(old, "qualified") && !strcmp(next, "new")) ||

         (!strcmp(old, "proposal") && !strcmp(next, "qualified"));
}

static int valid_reason(const char *reason) {
  if (!reason || !*reason)
    return 0;

  if (strlen(reason) > 480)
    return 0;

  return reason[strspn(reason, " \t\r\n")] != '\0';
}

kanban_status_t kanban_move(db_t *db, const char *id, const char *stage,
                            const char *actor, const char *reason,
                            PGresult **out) {
  PGconn *c = db->conn;
  PGresult *r = NULL;
  PGresult *closed = NULL;
  kanban_status_t status = KANBAN_ERROR;
  *out = NULL;
  if (!command(c, "BEGIN"))
    return KANBAN_ERROR;

  const char *idp[] = {id};
  r = PQexecParams(
      c, "SELECT current_stage FROM leads WHERE lead_id=$1::bigint FOR UPDATE",
      1, NULL, idp, NULL, NULL, 0);
  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK)
    goto fail;
  if (PQntuples(r) == 0) {
    status = KANBAN_NOT_FOUND;
    goto fail;
  }
  const char *old_stage = PQgetvalue(r, 0, 0);

  int forward = allowed(old_stage, stage);
  int backward = rollback_allowed(old_stage, stage);

  if (!forward && !backward) {
    status = KANBAN_CONFLICT;
    goto fail;
  }

  if (backward) {
    if (!actor || strcmp(actor, "role:manager")) {
      status = KANBAN_FORBIDDEN;
      goto fail;
    }

    if (!valid_reason(reason)) {
      status = KANBAN_INVALID;
      goto fail;
    }
  }

  if (reason && !valid_reason(reason)) {
    status = KANBAN_INVALID;
    goto fail;
  }

  if (!reason)
    reason = "Forward transition";

  PQclear(r);
  r = NULL;

  /* Close the old interval. Keep the returned timestamp for the next one. */
  closed = PQexecParams(
      c,
      "UPDATE lead_stages h SET "
      "left_at=GREATEST(clock_timestamp(),h.entered_at) "
      "FROM leads l WHERE l.lead_id=$1::bigint AND h.lead_id=l.lead_id "
      "AND h.stage=l.current_stage AND h.left_at IS NULL RETURNING "
      "h.left_at::text",
      1, NULL, idp, NULL, NULL, 0);
  if (!closed || PQresultStatus(closed) != PGRES_TUPLES_OK ||
      PQntuples(closed) != 1)
    goto fail;

  const char *history[] = {id, stage, PQgetvalue(closed, 0, 0), actor, reason};
  r = PQexecParams(
      c,
      "INSERT INTO lead_stages(lead_id,stage,entered_at,changed_by,reason) "
      "VALUES($1::bigint,$2,$3::timestamptz,$4,$5)",
      5, NULL, history, NULL, NULL, 0);
  if (!r || PQresultStatus(r) != PGRES_COMMAND_OK)
    goto fail;
  PQclear(r);
  r = NULL;
  PQclear(closed);
  closed = NULL;

  const char *update[] = {id, stage};
  r = PQexecParams(c,
                   "UPDATE leads SET current_stage=$2 WHERE lead_id=$1::bigint",
                   2, NULL, update, NULL, NULL, 0);
  if (!r || PQresultStatus(r) != PGRES_COMMAND_OK)
    goto fail;
  PQclear(r);
  r = NULL;

  r = PQexecParams(c,
                   "SELECT row_to_json(k)::text FROM kanban_leads k WHERE "
                   "lead_id=$1::bigint",
                   1, NULL, idp, NULL, NULL, 0);
  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK || PQntuples(r) != 1)
    goto fail;
  if (!command(c, "COMMIT"))
    goto fail;
  *out = r;
  return KANBAN_OK;

fail:
  if (status == KANBAN_ERROR)
    fprintf(stderr, "[DB] Stage update failed: %s\n", PQerrorMessage(c));
  PQclear(r);
  PQclear(closed);
  command(c, "ROLLBACK");
  return status;
}

PGresult *kanban_sources(db_t *db) {
  return PQexec(db->conn, "SELECT COALESCE("
                          "json_agg(s ORDER BY s.code),"
                          "'[]'::json"
                          ")::text "
                          "FROM (SELECT code, name FROM sources) s");
}

PGresult *kanban_managers(db_t *db) {
  return PQexec(db->conn, "SELECT COALESCE("
                          "json_agg(m ORDER BY m.name, m.manager_id),"
                          "'[]'::json"
                          ")::text "
                          "FROM ("
                          "SELECT manager_id::text AS manager_id, name "
                          "FROM managers"
                          ") m");
}

kanban_status_t kanban_create(db_t *db, const char *name, const char *source,
                              const char *owner_id, const char *actor,
                              PGresult **out) {
  PGconn *c = db->conn;

  PGresult *r = NULL;
  PGresult *created = NULL;

  kanban_status_t status = KANBAN_ERROR;

  *out = NULL;

  if (!command(c, "BEGIN"))
    return KANBAN_ERROR;

  const char *params[] = {name, source, owner_id};

  created = PQexecParams(c,
                         "INSERT INTO leads("
                         "name,source_code,current_stage,owner_id"
                         ") "
                         "VALUES($1,$2,'new',$3::bigint) "
                         "RETURNING lead_id::text,created_at::text",
                         3, NULL, params, NULL, NULL, 0);

  if (!created || PQresultStatus(created) != PGRES_TUPLES_OK) {

    const char *state =
        created ? PQresultErrorField(created, PG_DIAG_SQLSTATE) : NULL;

    if (state && (!strcmp(state, "23503") || !strcmp(state, "22021") ||
                  !strcmp(state, "22P02") || !strcmp(state, "22003"))) {

      status = KANBAN_INVALID;
    }

    goto fail;
  }

  if (PQntuples(created) != 1)
    goto fail;

  const char *history[] = {PQgetvalue(created, 0, 0), PQgetvalue(created, 0, 1),
                           actor};

  r = PQexecParams(c,
                   "INSERT INTO lead_stages("
                   "lead_id,stage,entered_at,changed_by,reason"
                   ") "
                   "VALUES("
                   "$1::bigint,'new',$2::timestamptz,"
                   "$3,'Lead created'"
                   ")",
                   3, NULL, history, NULL, NULL, 0);

  if (!r || PQresultStatus(r) != PGRES_COMMAND_OK)
    goto fail;

  PQclear(r);
  r = NULL;

  const char *id[] = {PQgetvalue(created, 0, 0)};

  r = PQexecParams(c,
                   "SELECT row_to_json(k)::text "
                   "FROM kanban_leads k "
                   "WHERE lead_id=$1::bigint",
                   1, NULL, id, NULL, NULL, 0);

  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK || PQntuples(r) != 1)
    goto fail;

  if (!command(c, "COMMIT"))
    goto fail;

  PQclear(created);

  *out = r;

  return KANBAN_OK;

fail:
  if (status == KANBAN_ERROR) {
    fprintf(stderr, "[DB] Lead creation failed: %s\n", PQerrorMessage(c));
  }

  PQclear(r);
  PQclear(created);

  command(c, "ROLLBACK");

  return status;
}

kanban_status_t kanban_update(db_t *db, const char *id, const char *name,
                              const char *source, const char *owner_id,
                              PGresult **out) {
  PGconn *c = db->conn;
  PGresult *r = NULL;

  kanban_status_t status = KANBAN_ERROR;

  *out = NULL;

  if (!command(c, "BEGIN"))
    return KANBAN_ERROR;

  const char *params[] = {id, name, source, owner_id};

  r = PQexecParams(c,
                   "UPDATE leads SET "
                   "name=$2, "
                   "source_code=$3, "
                   "owner_id=$4::bigint "
                   "WHERE lead_id=$1::bigint "
                   "RETURNING lead_id",
                   4, NULL, params, NULL, NULL, 0);

  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK) {

    const char *state = r ? PQresultErrorField(r, PG_DIAG_SQLSTATE) : NULL;

    if (state && (!strcmp(state, "23503") || !strcmp(state, "22021") ||
                  !strcmp(state, "22P02") || !strcmp(state, "22003"))) {

      status = KANBAN_INVALID;
    }

    goto fail;
  }

  if (PQntuples(r) == 0) {
    status = KANBAN_NOT_FOUND;
    goto fail;
  }

  if (PQntuples(r) != 1)
    goto fail;

  PQclear(r);
  r = NULL;

  const char *idp[] = {id};

  r = PQexecParams(c,
                   "SELECT row_to_json(k)::text "
                   "FROM kanban_leads k "
                   "WHERE lead_id=$1::bigint",
                   1, NULL, idp, NULL, NULL, 0);

  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK || PQntuples(r) != 1)
    goto fail;

  if (!command(c, "COMMIT"))
    goto fail;

  *out = r;

  return KANBAN_OK;

fail:
  if (status == KANBAN_ERROR) {
    fprintf(stderr, "[DB] Lead update failed: %s\n", PQerrorMessage(c));
  }

  PQclear(r);
  command(c, "ROLLBACK");

  return status;
}
