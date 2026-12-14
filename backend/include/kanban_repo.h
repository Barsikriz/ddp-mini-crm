#ifndef DDP_KANBAN_REPO_H
#define DDP_KANBAN_REPO_H
#include "db.h"

/* The caller owns a successful PGresult and must call PQclear(). */
PGresult *kanban_list(db_t *db, const char *source, const char *manager,
                      const char *from, const char *to);

typedef enum {
  KANBAN_OK,
  KANBAN_NOT_FOUND,
  KANBAN_CONFLICT,
  KANBAN_ERROR,
  KANBAN_INVALID,
  KANBAN_FORBIDDEN
} kanban_status_t;

/* One transaction; on success *out is an owned result with a JSON row. */
kanban_status_t kanban_move(db_t *db, const char *id, const char *stage,
                            const char *actor, const char *reason,
                            PGresult **out);

PGresult *kanban_get(db_t *db, const char *id);
PGresult *kanban_sources(db_t *db);
PGresult *kanban_managers(db_t *db);

kanban_status_t kanban_create(db_t *db, const char *name, const char *source,
                              const char *owner_id, const char *actor,
                              PGresult **out);

kanban_status_t kanban_update(db_t *db, const char *id, const char *name,
                              const char *source, const char *owner_id,
                              PGresult **out);

#endif
