#ifndef DDP_ANALYTICS_REPO_H
#define DDP_ANALYTICS_REPO_H

#include "db.h"

PGresult *analytics_funnel(db_t *db, const char *source, const char *manager,
                           const char *from, const char *to);

#endif
