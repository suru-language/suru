/*
 * test_ownership.c - SURU 0.14 shared ownership fixture harness (C side).
 *
 * Reads SIR 1 fixtures from tests/ownership and compiler-internal contract
 * overlays from tests/ownership/contracts.txt, then runs the C parity
 * ownership verifier. Prints "OWNERSHIP <path> <class|ok>" so the script can
 * compare byte-for-byte with the SURU-written verifier.
 */
#include "suru/ir.h"
#include "suru/sir.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef SURU_SOURCE_DIR
#define SURU_SOURCE_DIR "."
#endif

typedef struct {
    char fixture[128];
    char function[128];
    int param_index;
} ContractRow;

static int read_file_text(const char *path, char **out) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return 0; }
    long n = ftell(f);
    if (n < 0) { fclose(f); return 0; }
    rewind(f);
    char *buf = (char *)malloc((size_t)n + 1);
    if (!buf) { fclose(f); return 0; }
    size_t got = fread(buf, 1, (size_t)n, f);
    buf[got] = '\0';
    fclose(f);
    *out = buf;
    return 1;
}

static void fixture_base(const char *path, char *out, size_t cap) {
    const char *slash = strrchr(path, '/');
    const char *name = slash ? slash + 1 : path;
    const char *dot = strrchr(name, '.');
    size_t len = dot ? (size_t)(dot - name) : strlen(name);
    if (len >= cap) len = cap - 1;
    memcpy(out, name, len);
    out[len] = '\0';
}

static int load_contracts(ContractRow *rows, int max) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/tests/ownership/contracts.txt", SURU_SOURCE_DIR);
    char *text = NULL;
    if (!read_file_text(path, &text)) return 0;
    int n = 0;
    char *line = text;
    while (line && *line && n < max) {
        char *next = strchr(line, '\n');
        if (next) { *next = '\0'; next++; }
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p != '#' && *p != '\0') {
            char fixture[128], function[128], kind[64];
            int idx = 0;
            if (sscanf(p, "%127s %127s %d %63s", fixture, function, &idx, kind) == 4) {
                if (strcmp(kind, "borrowed") == 0) {
                    snprintf(rows[n].fixture, sizeof(rows[n].fixture), "%s", fixture);
                    snprintf(rows[n].function, sizeof(rows[n].function), "%s", function);
                    rows[n].param_index = idx;
                    n++;
                }
            }
        }
        line = next;
    }
    free(text);
    return n;
}

static int verify_fixture(const char *path, int contracts_only, int verbose) {
    ContractRow rows[64];
    int nrows = contracts_only ? 0 : load_contracts(rows, 64);
    char base[128];
    fixture_base(path, base, sizeof(base));
    IrOwnershipContract contracts[64];
    int nc = 0;
    for (int i = 0; i < nrows; i++) {
        if (strcmp(rows[i].fixture, base) == 0) {
            contracts[nc].function = rows[i].function;
            contracts[nc].param_index = rows[i].param_index;
            contracts[nc].borrowed = 1;
            nc++;
        }
    }
    char full[1024];
    const char *in_path = path;
    if (strncmp(path, "tests/ownership/", 16) == 0) {
        snprintf(full, sizeof(full), "%s/%s", SURU_SOURCE_DIR, path);
        in_path = full;
    }
    char *err = NULL;
    IrModule *m = sir_read_file(in_path, &err);
    if (!m) {
        if (verbose) fprintf(stderr, "sir read failed for %s: %s\n", path, err ? err : "?");
        free(err);
        printf("OWNERSHIP %s ERR\n", path);
        return 0;
    }
    char *cls = NULL;
    char *msg = NULL;
    int ok = ir_ownership_verify_with_contracts(m, contracts, nc, &cls, &msg);
    if (ok) {
        printf("OWNERSHIP %s ok\n", path);
    } else {
        printf("OWNERSHIP %s %s\n", path, cls ? cls : "unknown-ownership");
    }
    if (verbose && !ok) fprintf(stderr, "  %s: %s\n", cls ? cls : "?", msg ? msg : "");
    free(cls);
    free(msg);
    ir_free(m);
    return ok ? 1 : 2;
}

int main(int argc, char **argv) {
    if (argc >= 3 && strcmp(argv[1], "--fixture") == 0) {
        verify_fixture(argv[2], 0, 0);
        return 0;
    }
    char expected_path[1024];
    snprintf(expected_path, sizeof(expected_path),
             "%s/tests/ownership/ownership_expected.txt", SURU_SOURCE_DIR);
    char *text = NULL;
    if (!read_file_text(expected_path, &text)) {
        fprintf(stderr, "cannot read %s\n", expected_path);
        return 1;
    }
    int checks = 0, failures = 0;
    ContractRow rows[64];
    int nrows = load_contracts(rows, 64);
    char *line = text;
    while (line && *line) {
        char *next = strchr(line, '\n');
        if (next) { *next = '\0'; next++; }
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p != '#' && *p != '\0') {
            char fixture[256], expected[128];
            if (sscanf(p, "%255s %127s", fixture, expected) == 2) {
                checks++;
                char full[1024];
                snprintf(full, sizeof(full), "%s/tests/ownership/%s", SURU_SOURCE_DIR, fixture);
                char base[128];
                fixture_base(full, base, sizeof(base));
                IrOwnershipContract contracts[64];
                int nc = 0;
                for (int i = 0; i < nrows; i++) {
                    if (strcmp(rows[i].fixture, base) == 0) {
                        contracts[nc].function = rows[i].function;
                        contracts[nc].param_index = rows[i].param_index;
                        contracts[nc].borrowed = 1;
                        nc++;
                    }
                }
                char *err = NULL;
                IrModule *m = sir_read_file(full, &err);
                if (!m) {
                    printf("OWNERSHIP %s ERR\n", fixture);
                    failures++;
                    free(err);
                } else {
                    char *cls = NULL;
                    char *msg = NULL;
                    int ok = ir_ownership_verify_with_contracts(m, contracts, nc, &cls, &msg);
                    const char *actual = ok ? "ok" : (cls ? cls : "unknown-ownership");
                    printf("OWNERSHIP %s %s\n", fixture, actual);
                    if (strcmp(actual, expected) != 0) {
                        failures++;
                        fprintf(stderr, "FAIL %s: expected %s, got %s (%s)\n",
                                fixture, expected, actual, msg ? msg : "");
                    }
                    free(cls);
                    free(msg);
                    ir_free(m);
                }
            }
        }
        line = next;
    }
    free(text);
    printf("ownership C fixtures: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
