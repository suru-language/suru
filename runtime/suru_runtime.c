/*
 * suru_runtime.c - Minimal SURU runtime (0.3).
 *
 * Linked into every compiled SURU program. Provides `show` output
 * primitives and immutable list storage/access. Kept separate from both
 * the compiler and the LLVM backend.
 *
 * Memory strategy: lists and element arrays are allocated once with
 * malloc and never freed; the OS reclaims them at process exit. Lists are
 * immutable, so sharing them is safe and no GC/refcounting is needed.
 */
#include "suru_runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <stdint.h>

typedef enum {
    SURU_LIST_INT = 1,
    SURU_LIST_TEXT = 2,
    SURU_LIST_BOOL = 3
} SuruListKind;

struct SuruList {
    SuruListKind kind;
    long long length;
    void *elements;
};

/* ------------------------------------------------------------------ */
/*  Errors                                                              */
/* ------------------------------------------------------------------ */
static void runtime_error(const char *file, long long line,
                          const char *fmt, ...) {
    va_list args;
    fflush(stdout);
    if (file && file[0]) {
        fprintf(stderr, "%s:%lld: runtime error: ", file, line);
    } else {
        fputs("suru runtime error: ", stderr);
    }
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    exit(1);
}

static void *checked_alloc(size_t count, size_t elem_size) {
    if (elem_size != 0 && count > SIZE_MAX / elem_size) {
        runtime_error(NULL, 0, "list allocation overflow");
    }
    size_t total = count * elem_size;
    if (total == 0) total = 1;
    void *p = malloc(total);
    if (!p) runtime_error(NULL, 0, "out of memory allocating list");
    return p;
}

static SuruList *list_new(SuruListKind kind, long long count,
                          size_t elem_size, const void *values) {
    if (count < 0) runtime_error(NULL, 0, "negative list length");
    if (count > 0 && !values) runtime_error(NULL, 0, "null list elements");

    SuruList *list = (SuruList *)checked_alloc(1, sizeof(SuruList));
    list->kind = kind;
    list->length = count;
    list->elements = checked_alloc((size_t)count, elem_size);
    if (count > 0) {
        memcpy(list->elements, values, (size_t)count * elem_size);
    }
    return list;
}

static void check_access(const SuruList *list, SuruListKind kind,
                         long long index, const char *file, long long line,
                         const char *op) {
    if (!list) {
        runtime_error(file, line, "%s on a null list", op);
    }
    if (list->kind != kind) {
        runtime_error(file, line, "%s with a mismatched list element type", op);
    }
    if (index < 0 || index >= list->length) {
        runtime_error(file, line,
                      "%s index %lld out of range for list of length %lld",
                      op, index, list->length);
    }
}

/* ------------------------------------------------------------------ */
/*  Output                                                              */
/* ------------------------------------------------------------------ */
void suru_show_int(long long value) {
    printf("%lld\n", value);
}

void suru_show_text(const char *value) {
    if (!value) {
        fputs("(null)\n", stdout);
        return;
    }
    fputs(value, stdout);
    putchar('\n');
}

void suru_show_bool(int value) {
    fputs(value ? "true\n" : "false\n", stdout);
}

static void show_text_literal(const char *s) {
    fputs("text{", stdout);
    for (const char *p = s; *p; p++) {
        if (*p == '\\' || *p == '{' || *p == '}') putchar('\\');
        putchar(*p);
    }
    putchar('}');
}

void suru_show_list(const SuruList *list) {
    if (!list) {
        fputs("(null list)\n", stdout);
        return;
    }
    fputs("list{", stdout);
    for (long long i = 0; i < list->length; i++) {
        if (i > 0) fputs(", ", stdout);
        switch (list->kind) {
            case SURU_LIST_INT:
                printf("%lld", ((const long long *)list->elements)[i]);
                break;
            case SURU_LIST_BOOL:
                fputs(((const long long *)list->elements)[i] ? "true" : "false",
                      stdout);
                break;
            case SURU_LIST_TEXT:
                show_text_literal(((const char *const *)list->elements)[i]);
                break;
        }
    }
    fputs("}\n", stdout);
}

/* ------------------------------------------------------------------ */
/*  Construction                                                        */
/* ------------------------------------------------------------------ */
SuruList *suru_list_int(long long count, const long long *values) {
    return list_new(SURU_LIST_INT, count, sizeof(long long), values);
}

SuruList *suru_list_text(long long count, const char *const *values) {
    return list_new(SURU_LIST_TEXT, count, sizeof(char *), values);
}

SuruList *suru_list_bool(long long count, const long long *values) {
    return list_new(SURU_LIST_BOOL, count, sizeof(long long), values);
}

/* ------------------------------------------------------------------ */
/*  Length and access                                                   */
/* ------------------------------------------------------------------ */
long long suru_list_length(const SuruList *list) {
    if (!list) runtime_error(NULL, 0, "length of a null list");
    return list->length;
}

long long suru_list_at_int(const SuruList *list, long long index,
                           const char *file, long long line) {
    check_access(list, SURU_LIST_INT, index, file, line, "list index");
    return ((const long long *)list->elements)[index];
}

const char *suru_list_at_text(const SuruList *list, long long index,
                              const char *file, long long line) {
    check_access(list, SURU_LIST_TEXT, index, file, line, "list index");
    return ((const char *const *)list->elements)[index];
}

long long suru_list_at_bool(const SuruList *list, long long index,
                            const char *file, long long line) {
    check_access(list, SURU_LIST_BOOL, index, file, line, "list index");
    return ((const long long *)list->elements)[index];
}
