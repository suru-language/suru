/*
 * c_sir_sanitized.c - ASan+UBSan exercise of the C SIR adapter + verifier.
 *
 * Reads every .sir file listed on the command line through
 * `sir_read_file` -> `ir_verify` and frees every allocation, so the
 * sanitizers observe the full reader/verifier ownership path. Files under
 * `--valid` must read and verify cleanly; files under `--invalid` must be
 * rejected (reader failure or verifier failure). Any leak, overflow, or
 * assertion failure fails the test.
 *
 * Usage: c_sir_sanitized --valid <file.sir>... --invalid <file.sir>...
 */
#include "suru/sir.h"
#include "suru/ir.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

static void check_file(const char *path, int expect_valid) {
    char *serr = NULL;
    IrModule *m = sir_read_file(path, &serr);
    if (!m) {
        if (expect_valid) {
            fprintf(stderr, "FAIL: valid file rejected: %s (%s)\n",
                    path, serr ? serr : "unknown");
            failures++;
        }
        free(serr);
        return;
    }
    char *verr = NULL;
    int ok = ir_verify(m, &verr);
    if (expect_valid && !ok) {
        fprintf(stderr, "FAIL: valid file failed verification: %s (%s)\n",
                path, verr ? verr : "unknown");
        failures++;
    }
    if (!expect_valid && ok) {
        fprintf(stderr, "FAIL: invalid file accepted: %s\n", path);
        failures++;
    }
    free(verr);
    ir_free(m);
    free(serr);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s --valid <file.sir>... --invalid <file.sir>...\n",
                argv[0]);
        return 2;
    }
    int section = 0; /* 1 = valid, 2 = invalid */
    int nvalid = 0, ninvalid = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--valid") == 0) { section = 1; continue; }
        if (strcmp(argv[i], "--invalid") == 0) { section = 2; continue; }
        if (section == 0) {
            fprintf(stderr, "FAIL: file '%s' outside a --valid/--invalid section\n",
                    argv[i]);
            failures++;
            continue;
        }
        if (section == 1) nvalid++; else ninvalid++;
        check_file(argv[i], section == 1);
    }
    if (failures == 0) {
        printf("sir sanitized: %d valid + %d invalid files processed, clean\n",
               nvalid, ninvalid);
    }
    return failures ? 1 : 0;
}
