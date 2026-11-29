#include "db.h"
#include "lead.h"
#include "leads_repo.h"

#include <stdio.h>
#include <stdlib.h>

int main(void) {
  db_t db = {0};

  if (db_open(&db) != 0) {
    return EXIT_FAILURE;
  }

  lead_t leads[128];
  size_t count = 0;

  if (leads_repo_find_all(&db, leads, 128, &count) != 0) {
    db_close(&db);
    return EXIT_FAILURE;
  }

  printf("Leads: %zu\n", count);

  for (size_t i = 0; i < count; ++i) {
    printf("id=%lld source=%s stage=%s", (long long)leads[i].id,
           leads[i].source, leads[i].stage);

    if (leads[i].has_owner) {
      printf(" owner=%lld", (long long)leads[i].owner_id);
    } else {
      printf(" owner=NULL");
    }

    putchar('\n');
  }

  db_close(&db);

  return EXIT_SUCCESS;
}
