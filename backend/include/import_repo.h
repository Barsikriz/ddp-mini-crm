#ifndef DDP_IMPORT_REPO_H
#define DDP_IMPORT_REPO_H

#include "db.h"

typedef enum {
  IMPORT_OK,
  IMPORT_DUPLICATE,
  IMPORT_INVALID,
  IMPORT_CONFLICT,
  IMPORT_ERROR
} import_status_t;

import_status_t import_dataset(db_t *db, const char *leads_csv,
                               const char *history_csv, int *accepted);

#endif
