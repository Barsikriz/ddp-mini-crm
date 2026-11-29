#ifndef DDP_DB_H
#define DDP_DB_H

#include <libpq-fe.h>

typedef struct {
    PGconn *conn;
} db_t;

int db_open(db_t *db);
void db_close(db_t *db);

#endif
