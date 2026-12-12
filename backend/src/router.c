#include "router.h"
#include "analytics_repo.h"
#include "kanban_repo.h"
#include <cjson/cJSON.h>
#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int send_json(struct mg_connection *c, int status, const char *reason,
                     const char *body, const char *allow) {
  size_t n = strlen(body);
  mg_printf(
      c,
      "HTTP/1.1 %d %s\r\nContent-Type: application/json; charset=utf-8\r\n"
      "Content-Length: %zu\r\nConnection: close\r\n%s\r\n",
      status, reason, n, allow ? allow : "");
  mg_write(c, body, n);
  return status;
}
#define REPLY(c, s, r, b) send_json(c, s, r, b, NULL)

static int health(struct mg_connection *c, void *unused) {
  (void)unused;
  const struct mg_request_info *r = mg_get_request_info(c);
  if (strcmp(r->local_uri, "/health"))
    return REPLY(c, 404, "Not Found", "{\"error\":\"not found\"}");
  if (strcmp(r->request_method, "GET"))
    return send_json(c, 405, "Method Not Allowed",
                     "{\"error\":\"method not allowed\"}", "Allow: GET\r\n");
  return REPLY(c, 200, "OK", "{\"status\":\"ok\"}");
}

/* NULL means a filter was omitted or empty; -2 means it is too long. */
static int get_filter(const char *query, const char *key, char *buf, size_t cap,
                      const char **out) {
  *out = NULL;
  if (!query)
    return 0;
  int n = mg_get_var(query, strlen(query), key, buf, cap);
  if (n == -1 || n == 0)
    return 0;
  if (n < 0 || memchr(buf, '\0', (size_t)n))
    return -1;
  *out = buf;
  return 0;
}

static int date_shape(const char *s) {
  if (!s)
    return 1;
  if (strlen(s) != 10)
    return 0;
  for (size_t i = 0; i < 10; ++i) {
    if (i == 4 || i == 7) {
      if (s[i] != '-')
        return 0;
    } else if (s[i] < '0' || s[i] > '9')
      return 0;
  }
  return 1;
}

static int read_create_body(struct mg_connection *c,
                            const struct mg_request_info *req, cJSON **out) {
  char body[4097];

  *out = NULL;

  if (req->content_length <= 0)
    return 400;

  if (req->content_length > (long long)(sizeof body - 1))
    return 413;

  size_t total = (size_t)req->content_length;
  size_t used = 0;

  while (used < total) {
    int n = mg_read(c, body + used, total - used);

    if (n <= 0)
      return 400;

    used += (size_t)n;
  }

  if (memchr(body, '\0', used))
    return 400;

  body[used] = '\0';

  if (strstr(body, "\\u0000"))
    return 400;

  cJSON *json = cJSON_ParseWithOpts(body, NULL, 1);

  if (!cJSON_IsObject(json)) {
    cJSON_Delete(json);
    return 400;
  }

  *out = json;

  return 0;
}

static const char *json_string(const cJSON *json, const char *key) {
  const cJSON *item = cJSON_GetObjectItemCaseSensitive(json, key);

  return cJSON_IsString(item) ? item->valuestring : NULL;
}

static int valid_owner_id(const char *id) {
  if (!id || !*id)
    return 0;

  if (strlen(id) > 19)
    return 0;

  if (strspn(id, "0123456789") != strlen(id))
    return 0;

  errno = 0;

  uintmax_t value = strtoumax(id, NULL, 10);

  return !errno && value > 0 && value <= (uintmax_t)INT64_MAX;
}

static int valid_lead_fields(const char *name, const char *source,
                             const char *owner_id) {
  return name && *name && strlen(name) <= 480 &&
         name[strspn(name, " \t\r\n")] != '\0' && source && *source &&
         strlen(source) <= 127 && valid_owner_id(owner_id);
}

static int create_lead(struct mg_connection *c, db_t *db,
                       const struct mg_request_info *req) {
  const char *role = mg_get_header(c, "X-User-Role");

  if (!role || (strcmp(role, "manager") && strcmp(role, "head") &&
                strcmp(role, "admin"))) {

    return REPLY(c, 403, "Forbidden", "{\"error\":\"access denied\"}");
  }

  cJSON *json = NULL;

  int parse = read_create_body(c, req, &json);

  if (parse == 413) {
    return REPLY(c, 413, "Payload Too Large", "{\"error\":\"body too large\"}");
  }

  if (parse != 0) {
    return REPLY(c, 400, "Bad Request", "{\"error\":\"invalid JSON body\"}");
  }

  const char *name = json_string(json, "name");

  const char *source = json_string(json, "source");

  const char *owner_id = json_string(json, "owner_id");

  if (!name || !*name || strlen(name) > 480 ||
      name[strspn(name, " \t\r\n")] == '\0' || !source || !*source ||
      strlen(source) > 127 || !valid_owner_id(owner_id)) {

    cJSON_Delete(json);

    return REPLY(c, 400, "Bad Request",
                 "{\"error\":\"invalid name, source or owner_id\"}");
  }

  char actor[32];

  snprintf(actor, sizeof actor, "role:%s", role);

  PGresult *result = NULL;

  kanban_status_t status =
      kanban_create(db, name, source, owner_id, actor, &result);

  cJSON_Delete(json);

  if (status == KANBAN_INVALID) {
    return REPLY(c, 400, "Bad Request",
                 "{\"error\":\"unknown source or manager, or invalid text\"}");
  }

  if (status != KANBAN_OK) {
    return REPLY(c, 500, "Internal Server Error",
                 "{\"error\":\"lead creation failed\"}");
  }

  int rc = REPLY(c, 201, "Created", PQgetvalue(result, 0, 0));

  PQclear(result);

  return rc;
}

static int list_leads(struct mg_connection *c, db_t *db,
                      const struct mg_request_info *req) {
  char sb[128], mb[256], fb[16], tb[16];
  const char *s, *m, *f, *t;
  if (get_filter(req->query_string, "source", sb, sizeof sb, &s) ||
      get_filter(req->query_string, "manager", mb, sizeof mb, &m) ||
      get_filter(req->query_string, "dateFrom", fb, sizeof fb, &f) ||
      get_filter(req->query_string, "dateTo", tb, sizeof tb, &t) ||
      !date_shape(f) || !date_shape(t) || (f && t && strcmp(f, t) > 0))
    return REPLY(c, 400, "Bad Request", "{\"error\":\"invalid filters\"}");
  PGresult *r = kanban_list(db, s, m, f, t);
  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK || PQntuples(r) != 1) {
    const char *state = r ? PQresultErrorField(r, PG_DIAG_SQLSTATE) : NULL;
    int bad = state && (!strcmp(state, "22007") || !strcmp(state, "22008") ||
                        !strcmp(state, "22021"));
    if (!bad)
      fprintf(stderr, "[DB] %s", PQerrorMessage(db->conn));
    PQclear(r);
    if (bad)
      return REPLY(c, 400, "Bad Request",
                   "{\"error\":\"invalid filter value\"}");
    return REPLY(c, 500, "Internal Server Error",
                 "{\"error\":\"database query failed\"}");
  }
  int status = REPLY(c, 200, "OK", PQgetvalue(r, 0, 0));
  PQclear(r);
  return status;
}

static int parse_lead_uri(const char *uri, char id[32], const char *suffix) {
  const char prefix[] = "/api/leads/";

  if (strncmp(uri, prefix, sizeof prefix - 1))
    return 0;

  const char *p = uri + sizeof prefix - 1;

  size_t n = strspn(p, "0123456789");

  if (!n || n >= 32 || strcmp(p + n, suffix))
    return 0;

  memcpy(id, p, n);

  id[n] = '\0';

  errno = 0;

  uintmax_t value = strtoumax(id, NULL, 10);

  return !errno && value > 0 && value <= UINT64_C(9007199254740991);
}

static int move_lead(struct mg_connection *c, db_t *db,
                     const struct mg_request_info *req, const char *id) {
  const char *role = mg_get_header(c, "X-User-Role");
  /* DEMO ONLY: the header is supplied by the UI, not authenticated. */
  if (!role || (strcmp(role, "manager") && strcmp(role, "head") &&
                strcmp(role, "admin")))
    return REPLY(c, 403, "Forbidden", "{\"error\":\"access denied\"}");
  char body[4097];
  if (req->content_length <= 0)
    return REPLY(c, 400, "Bad Request", "{\"error\":\"JSON body required\"}");
  if (req->content_length > (long long)(sizeof body - 1))
    return REPLY(c, 413, "Payload Too Large", "{\"error\":\"body too large\"}");
  size_t total = (size_t)req->content_length, used = 0;
  while (used < total) {
    int n = mg_read(c, body + used, total - used);
    if (n <= 0)
      return REPLY(c, 400, "Bad Request", "{\"error\":\"incomplete body\"}");
    used += (size_t)n;
  }
  if (memchr(body, '\0', used))
    return REPLY(c, 400, "Bad Request", "{\"error\":\"invalid JSON\"}");
  body[used] = '\0';
  if (strstr(body, "\\u0000")) {
    return REPLY(c, 400, "Bad Request", "{\"error\":\"invalid JSON string\"}");
  }
  cJSON *json = cJSON_ParseWithOpts(body, NULL, 1);
  if (!cJSON_IsObject(json)) {
    cJSON_Delete(json);
    return REPLY(c, 400, "Bad Request", "{\"error\":\"invalid JSON\"}");
  }
  const cJSON *stage = cJSON_GetObjectItemCaseSensitive(json, "stage");
  const cJSON *reason = cJSON_GetObjectItemCaseSensitive(json, "reason");
  if (!cJSON_IsString(stage) || !stage->valuestring ||
      (strcmp(stage->valuestring, "new") &&
       strcmp(stage->valuestring, "qualified") &&
       strcmp(stage->valuestring, "proposal") &&
       strcmp(stage->valuestring, "won") &&
       strcmp(stage->valuestring, "lost")) ||
      (reason && (!cJSON_IsString(reason) || !reason->valuestring))) {
    cJSON_Delete(json);
    return REPLY(c, 400, "Bad Request",
                 "{\"error\":\"invalid stage or reason\"}");
  }
  char actor[32];
  snprintf(actor, sizeof actor, "role:%s", role);
  PGresult *result = NULL;
  kanban_status_t status =
      kanban_move(db, id, stage->valuestring, actor,
                  reason ? reason->valuestring : NULL, &result);
  cJSON_Delete(json);
  if (status == KANBAN_NOT_FOUND)
    return REPLY(c, 404, "Not Found", "{\"error\":\"lead not found\"}");
  if (status == KANBAN_CONFLICT)
    return REPLY(c, 409, "Conflict",
                 "{\"error\":\"invalid stage transition\"}");
  if (status == KANBAN_INVALID) {
    return REPLY(c, 400, "Bad Request",
                 "{\"error\":\"invalid or missing reason\"}");
  }

  if (status == KANBAN_FORBIDDEN) {
    return REPLY(c, 403, "Forbidden",
                 "{\"error\":\"only manager can roll back stage\"}");
  }

  if (status != KANBAN_OK)
    return REPLY(c, 500, "Internal Server Error",
                 "{\"error\":\"stage update failed\"}");
  int rc = REPLY(c, 200, "OK", PQgetvalue(result, 0, 0));
  PQclear(result);
  return rc;
}

static int update_lead(struct mg_connection *c, db_t *db,
                       const struct mg_request_info *req, const char *id) {
  const char *role = mg_get_header(c, "X-User-Role");

  if (!role || (strcmp(role, "manager") && strcmp(role, "head") &&
                strcmp(role, "admin"))) {

    return REPLY(c, 403, "Forbidden", "{\"error\":\"access denied\"}");
  }

  cJSON *json = NULL;

  int parse = read_create_body(c, req, &json);

  if (parse == 413) {
    return REPLY(c, 413, "Payload Too Large", "{\"error\":\"body too large\"}");
  }

  if (parse != 0) {
    return REPLY(c, 400, "Bad Request", "{\"error\":\"invalid JSON body\"}");
  }

  const char *name = json_string(json, "name");

  const char *source = json_string(json, "source");

  const char *owner_id = json_string(json, "owner_id");

  if (!valid_lead_fields(name, source, owner_id)) {

    cJSON_Delete(json);

    return REPLY(c, 400, "Bad Request",
                 "{\"error\":\"invalid name, source or owner_id\"}");
  }

  const cJSON *field = NULL;

  cJSON_ArrayForEach(field, json) {
    if (!field->string ||
        (strcmp(field->string, "name") && strcmp(field->string, "source") &&
         strcmp(field->string, "owner_id"))) {

      cJSON_Delete(json);

      return REPLY(c, 400, "Bad Request", "{\"error\":\"unsupported field\"}");
    }
  }

  PGresult *result = NULL;

  kanban_status_t status =
      kanban_update(db, id, name, source, owner_id, &result);

  cJSON_Delete(json);

  if (status == KANBAN_NOT_FOUND) {
    return REPLY(c, 404, "Not Found", "{\"error\":\"lead not found\"}");
  }

  if (status == KANBAN_INVALID) {
    return REPLY(c, 400, "Bad Request",
                 "{\"error\":\"invalid source, manager or text\"}");
  }

  if (status != KANBAN_OK) {
    return REPLY(c, 500, "Internal Server Error",
                 "{\"error\":\"lead update failed\"}");
  }

  int rc = REPLY(c, 200, "OK", PQgetvalue(result, 0, 0));

  PQclear(result);

  return rc;
}

static int leads(struct mg_connection *c, void *data) {
  db_t *db = data;

  const struct mg_request_info *req = mg_get_request_info(c);

  if (!strcmp(req->local_uri, "/api/leads") ||
      !strcmp(req->local_uri, "/leads")) {

    if (!strcmp(req->request_method, "GET"))
      return list_leads(c, db, req);

    if (!strcmp(req->request_method, "POST"))
      return create_lead(c, db, req);

    return send_json(c, 405, "Method Not Allowed",
                     "{\"error\":\"method not allowed\"}",
                     "Allow: GET, POST\r\n");
  }

  char id[32];

  if (parse_lead_uri(req->local_uri, id, "/stage")) {

    if (strcmp(req->request_method, "PATCH")) {
      return send_json(c, 405, "Method Not Allowed",
                       "{\"error\":\"method not allowed\"}",
                       "Allow: PATCH\r\n");
    }

    return move_lead(c, db, req, id);
  }

  if (parse_lead_uri(req->local_uri, id, "")) {

    if (strcmp(req->request_method, "PUT")) {
      return send_json(c, 405, "Method Not Allowed",
                       "{\"error\":\"method not allowed\"}", "Allow: PUT\r\n");
    }

    return update_lead(c, db, req, id);
  }

  return REPLY(c, 404, "Not Found", "{\"error\":\"not found\"}");
}

static int dictionaries(struct mg_connection *c, void *data) {
  db_t *db = data;

  const struct mg_request_info *req = mg_get_request_info(c);

  int sources = !strcmp(req->local_uri, "/api/sources");

  if (!sources && strcmp(req->local_uri, "/api/managers")) {

    return REPLY(c, 404, "Not Found", "{\"error\":\"not found\"}");
  }

  if (strcmp(req->request_method, "GET")) {
    return send_json(c, 405, "Method Not Allowed",
                     "{\"error\":\"method not allowed\"}", "Allow: GET\r\n");
  }

  PGresult *r = sources ? kanban_sources(db) : kanban_managers(db);

  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK || PQntuples(r) != 1) {

    fprintf(stderr, "[DB] %s", PQerrorMessage(db->conn));

    PQclear(r);

    return REPLY(c, 500, "Internal Server Error",
                 "{\"error\":\"database query failed\"}");
  }

  int status = REPLY(c, 200, "OK", PQgetvalue(r, 0, 0));

  PQclear(r);

  return status;
}

static int funnel(struct mg_connection *c, void *data) {
  db_t *db = data;

  const struct mg_request_info *req = mg_get_request_info(c);

  if (strcmp(req->local_uri, "/api/reports/funnel")) {
    return REPLY(c, 404, "Not Found", "{\"error\":\"not found\"}");
  }

  if (strcmp(req->request_method, "GET")) {
    return send_json(c, 405, "Method Not Allowed",
                     "{\"error\":\"method not allowed\"}", "Allow: GET\r\n");
  }

  char sb[128], mb[256], fb[16], tb[16];
  const char *s, *m, *f, *t;

  if (get_filter(req->query_string, "source", sb, sizeof sb, &s) ||

      get_filter(req->query_string, "manager", mb, sizeof mb, &m) ||

      get_filter(req->query_string, "dateFrom", fb, sizeof fb, &f) ||

      get_filter(req->query_string, "dateTo", tb, sizeof tb, &t) ||

      !date_shape(f) || !date_shape(t) || (f && t && strcmp(f, t) > 0)) {
    return REPLY(c, 400, "Bad Request", "{\"error\":\"invalid filters\"}");
  }

  PGresult *r = analytics_funnel(db, s, m, f, t);

  if (!r || PQresultStatus(r) != PGRES_TUPLES_OK || PQntuples(r) != 1) {

    const char *state = r ? PQresultErrorField(r, PG_DIAG_SQLSTATE) : NULL;

    int bad = state && (!strcmp(state, "22007") || !strcmp(state, "22008") ||
                        !strcmp(state, "22021"));

    if (!bad)
      fprintf(stderr, "[DB] %s", PQerrorMessage(db->conn));

    PQclear(r);

    if (bad) {
      return REPLY(c, 400, "Bad Request",
                   "{\"error\":\"invalid filter value\"}");
    }

    return REPLY(c, 500, "Internal Server Error",
                 "{\"error\":\"analytics query failed\"}");
  }

  int rc = REPLY(c, 200, "OK", PQgetvalue(r, 0, 0));

  PQclear(r);

  return rc;
}

void router_register(struct mg_context *ctx, db_t *db) {
  mg_set_request_handler(ctx, "/health", health, NULL);
  mg_set_request_handler(ctx, "/api/leads", leads, db);
  mg_set_request_handler(ctx, "/leads", leads, db);
  mg_set_request_handler(ctx, "/api/sources", dictionaries, db);

  mg_set_request_handler(ctx, "/api/managers", dictionaries, db);
  mg_set_request_handler(ctx, "/api/reports/funnel", funnel, db);
}
