#include "test.h"

#include "suru/backend.h"

#include <string.h>

static int test_backend_info(void)
{
    SuruBackendInfo backend = suru_backend_info();

    SURU_CHECK(backend.name != NULL);
    SURU_CHECK(backend.version != NULL);
    SURU_CHECK(strcmp(backend.name, "LLVM") == 0);
    SURU_CHECK(strcmp(backend.version, "21.1.8") == 0);
    return 0;
}

static int test_backend_probe(void)
{
    SURU_CHECK(suru_backend_probe());
    return 0;
}

int main(void)
{
    if (test_backend_info() != 0) {
        return 1;
    }

    if (test_backend_probe() != 0) {
        return 1;
    }

    puts("2 backend tests passed");
    return 0;
}
