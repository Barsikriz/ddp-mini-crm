#include "db.h"

#include <stdio.h>
#include <stdlib.h>

static const char *env_required(const char *name) {
  const char *value = getenv(name);

  if (value == NULL || value[0] == '\0') {
    fprintf(stderr, "Missing environment variable: %s\n", name);
    return NULL;
  }

  return value;
}

int db_open(db_t *db) {
  const char *host = env_required("DB_HOST");
  const char *port = env_required("DB_PORT");
  const char *name = env_required("DB_NAME");
  const char *user = env_required("DB_USER");
  const char *password = env_required("DB_PASSWORD");

  if (host == NULL || port == NULL || name == NULL || user == NULL ||
      password == NULL) {
    return -1;
  }

  const char *keywords[] = {
      "host", "port", "dbname", "user", "password", "application_name", NULL};

  const char *values[] = {host,     port,           name, user,
                          password, "ddp-mini-crm", NULL};

  db->conn = PQconnectdbParams(keywords, values, 0);

  if (db->conn == NULL) {
    fprintf(stderr, "PQconnectdbParams returned NULL\n");
    return -1;
  }

  if (PQstatus(db->conn) != CONNECTION_OK) {
    fprintf(stderr, "Database connection failed: %s", PQerrorMessage(db->conn));

    PQfinish(db->conn);
    db->conn = NULL;

    return -1;
  }

  return 0;
}

void db_close(db_t *db) {
  if (db->conn != NULL) {
    PQfinish(db->conn);
    db->conn = NULL;
  }
}
