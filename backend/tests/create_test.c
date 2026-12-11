#include "kanban_repo.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
  if (argc != 4) {
    fprintf(stderr, "Usage: %s NAME SOURCE OWNER_ID\n", argv[0]);

    return EXIT_FAILURE;
  }

  db_t db = {0};

  if (db_open(&db) != 0)
    return EXIT_FAILURE;

  PGresult *result = NULL;

  kanban_status_t status =
      kanban_create(&db, argv[1], argv[2], argv[3], "test", &result);

  if (status != KANBAN_OK) {
    fprintf(stderr, "Status: %d\n", status);

    db_close(&db);

    return EXIT_FAILURE;
  }

  printf("%s\n", PQgetvalue(result, 0, 0));

  PQclear(result);
  db_close(&db);

  return EXIT_SUCCESS;
}
