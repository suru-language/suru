#ifndef SURU_BACKEND_H
#define SURU_BACKEND_H

#include <stdbool.h>

typedef struct {
    const char *name;
    const char *version;
} SuruBackendInfo;

SuruBackendInfo suru_backend_info(void);
bool suru_backend_probe(void);

#endif
