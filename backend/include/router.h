#ifndef DDP_ROUTER_H
#define DDP_ROUTER_H

#include "db.h"
#include <civetweb.h>

void router_register(struct mg_context *ctx, db_t *db);

#endif
