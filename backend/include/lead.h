#ifndef DDP_LEAD_H
#define DDP_LEAD_H

#include <stdint.h>

#define LEAD_SOURCE_MAX 64
#define LEAD_STAGE_MAX  32

typedef struct {
    int64_t id;

    char source[LEAD_SOURCE_MAX];
    char stage[LEAD_STAGE_MAX];

    int64_t owner_id;
    int has_owner;
} lead_t;

#endif
