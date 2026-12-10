#include "suru/backend.h"
#include "suru/version.h"

#include <stdio.h>
#include <string.h>

enum {
    SURU_EXIT_FAILURE = 1,
    SURU_EXIT_USAGE = 2,
};

static void print_usage(void)
{
    fputs("Usage: suru version\n", stderr);
}

static int print_version(void)
{
    SuruBackendInfo backend = suru_backend_info();

    if (!suru_backend_probe()) {
        fputs("suru: LLVM backend initialization failed\n", stderr);
        return SURU_EXIT_FAILURE;
    }

    printf("SURU %s\n", SURU_VERSION_STRING);
    printf("%s backend %s\n", backend.name, backend.version);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fputs("suru: missing command\n", stderr);
        print_usage();
        return SURU_EXIT_USAGE;
    }

    if (argc > 2) {
        fprintf(stderr, "suru: command '%s' accepts no arguments\n", argv[1]);
        print_usage();
        return SURU_EXIT_USAGE;
    }

    if (strcmp(argv[1], "version") != 0) {
        fprintf(stderr, "suru: unsupported command '%s'\n", argv[1]);
        print_usage();
        return SURU_EXIT_USAGE;
    }

    return print_version();
}
