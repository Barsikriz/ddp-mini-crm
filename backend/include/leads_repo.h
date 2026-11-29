#ifndef DDP_LEADS_REPO_H
#define DDP_LEADS_REPO_H

#include "db.h"
#include "lead.h"

#include <stddef.h>

int leads_repo_find_all(db_t *db, lead_t *out, size_t capacity, size_t *count);

#endif
