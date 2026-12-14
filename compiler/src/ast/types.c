#include "suru/types.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

const struct SuruTypeDesc suru_type_none_desc  = { SURU_TYPE_NONE, NULL, NULL };
const struct SuruTypeDesc suru_type_int_desc     = { SURU_TYPE_INT, NULL, NULL };
const struct SuruTypeDesc suru_type_text_desc    = { SURU_TYPE_TEXT, NULL, NULL };
const struct SuruTypeDesc suru_type_bool_desc    = { SURU_TYPE_BOOL, NULL, NULL };
const struct SuruTypeDesc suru_type_nothing_desc = { SURU_TYPE_NOTHING, NULL, NULL };
const struct SuruTypeDesc suru_type_error_desc   = { SURU_TYPE_ERROR, NULL, NULL };

/* Interned collection descriptors. The table is process-lifetime: types are
 * finite trees, and a compilation's distinct types are bounded by its
 * source text, so no reclamation is required (documented decision). */
typedef struct InternEntry {
    struct SuruTypeDesc desc;
    struct InternEntry *next;
} InternEntry;

static InternEntry *intern_table = NULL;

static SuruType intern(SuruTypeKind kind, SuruType a, SuruType b) {
    for (InternEntry *e = intern_table; e; e = e->next) {
        if (e->desc.kind == kind && e->desc.a == a && e->desc.b == b) {
            return &e->desc;
        }
    }
    InternEntry *e = (InternEntry *)calloc(1, sizeof(InternEntry));
    if (!e) {
        fputs("suru: out of memory interning type\n", stderr);
        exit(1);
    }
    e->desc.kind = kind;
    e->desc.a = a;
    e->desc.b = b;
    e->next = intern_table;
    intern_table = e;
    return &e->desc;
}

SuruType suru_type_list(SuruType element) {
    return intern(SURU_TYPE_LIST, element, NULL);
}

SuruType suru_type_set(SuruType element) {
    return intern(SURU_TYPE_SET, element, NULL);
}

SuruType suru_type_map(SuruType key, SuruType value) {
    return intern(SURU_TYPE_MAP, key, value);
}

SuruTypeKind suru_type_kind(SuruType type) {
    return type ? type->kind : SURU_TYPE_ERROR;
}

int suru_type_is_list(SuruType type) { return suru_type_kind(type) == SURU_TYPE_LIST; }
int suru_type_is_set(SuruType type)  { return suru_type_kind(type) == SURU_TYPE_SET; }
int suru_type_is_map(SuruType type)  { return suru_type_kind(type) == SURU_TYPE_MAP; }

int suru_type_is_collection(SuruType type) {
    SuruTypeKind k = suru_type_kind(type);
    return k == SURU_TYPE_LIST || k == SURU_TYPE_SET || k == SURU_TYPE_MAP;
}

int suru_type_is_scalar(SuruType type) {
    SuruTypeKind k = suru_type_kind(type);
    return k == SURU_TYPE_INT || k == SURU_TYPE_TEXT || k == SURU_TYPE_BOOL;
}

int suru_type_is_value(SuruType type) {
    return suru_type_is_scalar(type) || suru_type_is_collection(type);
}

int suru_type_is_reference(SuruType type) {
    return suru_type_is_collection(type) || suru_type_kind(type) == SURU_TYPE_TEXT;
}

SuruType suru_type_element(SuruType type) {
    return (type && (type->kind == SURU_TYPE_LIST || type->kind == SURU_TYPE_SET))
               ? type->a : TYPE_ERROR;
}

SuruType suru_type_key(SuruType type) {
    return (type && type->kind == SURU_TYPE_MAP) ? type->a : TYPE_ERROR;
}

SuruType suru_type_value(SuruType type) {
    return (type && type->kind == SURU_TYPE_MAP) ? type->b : TYPE_ERROR;
}

const char *suru_type_to_string(SuruType type) {
    /* Bounded recursion over finite types; a small ring of buffers keeps
     * the result usable for several types in one diagnostic call. */
    static char buffers[8][256];
    static int next = 0;
    char *buf = buffers[next];
    next = (next + 1) % 8;
    if (!type) {
        snprintf(buf, 256, "<null type>");
        return buf;
    }
    switch (type->kind) {
        case SURU_TYPE_NONE:    snprintf(buf, 256, "<none>"); break;
        case SURU_TYPE_INT:     snprintf(buf, 256, "Int"); break;
        case SURU_TYPE_TEXT:    snprintf(buf, 256, "Text"); break;
        case SURU_TYPE_BOOL:    snprintf(buf, 256, "Bool"); break;
        case SURU_TYPE_NOTHING: snprintf(buf, 256, "Nothing"); break;
        case SURU_TYPE_ERROR:   snprintf(buf, 256, "<error>"); break;
        case SURU_TYPE_LIST:
            snprintf(buf, 256, "List of %s", suru_type_to_string(type->a));
            break;
        case SURU_TYPE_SET:
            snprintf(buf, 256, "Set of %s", suru_type_to_string(type->a));
            break;
        case SURU_TYPE_MAP:
            snprintf(buf, 256, "Map of %s to %s",
                     suru_type_to_string(type->a),
                     suru_type_to_string(type->b));
            break;
    }
    return buf;
}
