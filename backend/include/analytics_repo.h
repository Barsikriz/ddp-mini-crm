#ifndef DDP_ANALYTICS_REPO_H
#define DDP_ANALYTICS_REPO_H

#include "db.h"

PGresult *analytics_funnel(db_t *db, const char *source, const char *manager,
                           const char *from, const char *to);

PGresult *analytics_sources(db_t *db, const char *source, const char *manager,
                            const char *from, const char *to);
PGresult *analytics_export(db_t *db, const char *source, const char *manager,
                           const char *from, const char *to, int as_json);

PGresult *analytics_snapshot(db_t *db);
#endif
