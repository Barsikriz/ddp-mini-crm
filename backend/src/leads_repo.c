#include "leads_repo.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int parse_i64(const char *text, int64_t *out) {
  char *end = NULL;

  errno = 0;

  long long value = strtoll(text, &end, 10);

  if (errno != 0 || end == text || *end != '\0') {
    return -1;
  }

  *out = (int64_t)value;

  return 0;
}

int leads_repo_find_all(db_t *db, lead_t *out, size_t capacity, size_t *count) {
  *count = 0;

  PGresult *res = PQexec(db->conn,

                         "SELECT "
                         "lead_id, "
                         "source_code, "
                         "current_stage, "
                         "owner_id "
                         "FROM leads "
                         "ORDER BY lead_id;");

  if (PQresultStatus(res) != PGRES_TUPLES_OK) {
    fprintf(stderr, "leads query failed: %s", PQerrorMessage(db->conn));

    PQclear(res);

    return -1;
  }

  int rows = PQntuples(res);

  if ((size_t)rows > capacity) {
    fprintf(stderr,
            "lead buffer too small: "
            "%d rows, capacity %zu\n",
            rows, capacity);

    PQclear(res);

    return -1;
  }

  for (int i = 0; i < rows; ++i) {
    lead_t *lead = &out[i];

    if (parse_i64(PQgetvalue(res, i, 0), &lead->id) != 0) {
      PQclear(res);
      return -1;
    }

    snprintf(lead->source, sizeof(lead->source), "%s", PQgetvalue(res, i, 1));

    snprintf(lead->stage, sizeof(lead->stage), "%s", PQgetvalue(res, i, 2));

    if (PQgetisnull(res, i, 3)) {
      lead->has_owner = 0;
      lead->owner_id = 0;
    } else {
      lead->has_owner = 1;

      if (parse_i64(PQgetvalue(res, i, 3), &lead->owner_id) != 0) {
        PQclear(res);
        return -1;
      }
    }
  }

  *count = (size_t)rows;

  PQclear(res);

  return 0;
}
