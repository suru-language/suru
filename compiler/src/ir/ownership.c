/*
 * ownership.c - SURU 0.14 compiler ownership verification (C parity pass).
 *
 * Abstract-interprets the existing IR ownership contract (no SIR/IR format
 * change): reference loads retain, stores transfer, calls consume caller
 * temps and transfer owned arguments to the callee, mutators require a
 * detached unique target, and exits must have released owned slots/temps.
 * Mirrored by compiler/selfhost/ownership/*.suru; canonical classes are
 * compared by tests/ownership.
 */
#include "suru/ir.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    OWN_ABSENT = 0,
    OWN_UNINITIALIZED,
    OWN_OWNED,
    OWN_BORROWED,
    OWN_SHARED,
    OWN_TRANSFERRED,
    OWN_RELEASED,
    OWN_INVALID,
    OWN_UNKNOWN
} OwnState;

typedef struct {
    char *name;
    unsigned char state;
} OwnEntry;

typedef struct {
    OwnEntry *items;
    int n;
    int cap;
} OwnMap;

typedef struct {
    const char *cls;
    char *msg;
} OwnCtx;

static const char *own_state_name(OwnState s) {
    switch (s) {
        case OWN_ABSENT: return "absent";
        case OWN_UNINITIALIZED: return "uninitialized";
        case OWN_OWNED: return "owned";
        case OWN_BORROWED: return "borrowed";
        case OWN_SHARED: return "shared";
        case OWN_TRANSFERRED: return "transferred";
        case OWN_RELEASED: return "released";
        case OWN_INVALID: return "invalid";
        case OWN_UNKNOWN: return "unknown";
    }
    return "unknown";
}

static void own_map_init(OwnMap *m) {
    m->items = NULL;
    m->n = 0;
    m->cap = 0;
}

static void own_map_free(OwnMap *m) {
    if (!m) return;
    for (int i = 0; i < m->n; i++) free(m->items[i].name);
    free(m->items);
    m->items = NULL;
    m->n = 0;
    m->cap = 0;
}

static OwnState own_map_get(const OwnMap *m, const char *name) {
    if (!m || !name) return OWN_ABSENT;
    for (int i = 0; i < m->n; i++) {
        if (strcmp(m->items[i].name, name) == 0)
            return (OwnState)m->items[i].state;
    }
    return OWN_ABSENT;
}

static void own_map_set(OwnMap *m, const char *name, OwnState st) {
    if (!m || !name || !name[0]) return;
    for (int i = 0; i < m->n; i++) {
        if (strcmp(m->items[i].name, name) == 0) {
            m->items[i].state = (unsigned char)st;
            return;
        }
    }
    if (m->n == m->cap) {
        int ncap = m->cap ? m->cap * 2 : 8;
        OwnEntry *ni = (OwnEntry *)realloc(m->items, (size_t)ncap * sizeof(OwnEntry));
        if (!ni) return;
        m->items = ni;
        m->cap = ncap;
    }
    m->items[m->n].name = strdup(name);
    m->items[m->n].state = (unsigned char)st;
    m->n++;
}

static void own_map_copy(OwnMap *dst, const OwnMap *src) {
    own_map_init(dst);
    if (!src) return;
    for (int i = 0; i < src->n; i++)
        own_map_set(dst, src->items[i].name, (OwnState)src->items[i].state);
}

static void own_temp_name(int temp, char buf[32]) {
    snprintf(buf, 32, "%%t%d", temp);
}

static int own_fail(OwnCtx *ctx, const char *cls, const char *fmt, ...) {
    if (!ctx) return 0;
    if (!ctx->msg) {
        ctx->cls = cls;
        va_list ap;
        va_start(ap, fmt);
        va_list ap2;
        va_copy(ap2, ap);
        int n = vsnprintf(NULL, 0, fmt, ap);
        va_end(ap);
        if (n < 0) n = 0;
        ctx->msg = (char *)malloc((size_t)n + 1);
        if (ctx->msg) vsnprintf(ctx->msg, (size_t)n + 1, fmt, ap2);
        va_end(ap2);
    }
    return 0;
}

typedef struct {
    const IrOwnershipContract *items;
    int n;
} OwnContracts;

static int own_contract_borrowed(const OwnContracts *c, const char *fn,
                                 int param_index) {
    if (!c || !c->items) return 0;
    for (int i = 0; i < c->n; i++) {
        if (c->items[i].function &&
            strcmp(c->items[i].function, fn) == 0 &&
            c->items[i].param_index == param_index &&
            c->items[i].borrowed)
            return 1;
    }
    return 0;
}

static int own_is_global_slot(const IrModule *m, const char *name) {
    if (!m || !name) return 0;
    for (int i = 0; i < m->n_globals; i++) {
        const IrGlobal *g = &m->globals[i];
        if (g->slot && strcmp(g->slot, name) == 0) return 1;
        if (g->name) {
            const char *dollar = strchr(name, '$');
            size_t len = dollar ? (size_t)(dollar - name) : strlen(name);
            if (len == strlen(g->name) && strncmp(name, g->name, len) == 0)
                return 1;
        }
    }
    return 0;
}

static SuruType own_callee_ret(const IrModule *m, const char *callee) {
    if (!m || !callee) return TYPE_NONE;
    for (int i = 0; i < m->n_functions; i++) {
        if (strcmp(m->functions[i].name, callee) == 0)
            return m->functions[i].ret_type;
    }
    return TYPE_NONE;
}

static int own_dest_is_ref(const IrModule *m, const IrInstr *in,
                           const OwnMap *st) {
    if (!in || in->dest < 0) return 0;
    if (suru_type_is_reference(in->dest_type)) return 1;
    if (in->dest_type != TYPE_NONE && in->dest_type != TYPE_ERROR) return 0;
    switch (in->op) {
        case IR_CONST_TEXT:
        case IR_LIST_MAKE:
        case IR_SET_MAKE:
        case IR_MAP_MAKE:
        case IR_TEXT_AT:
        case IR_TEXT_GATHER:
        case IR_TEXT_READ:
        case IR_TEXT_JOIN:
        case IR_TEXT_OF:
        case IR_TEXT_CHAR_AT_BYTE:
        case IR_ARG:
        case IR_SET_SORTED:
        case IR_MAP_SORTED_KEYS:
        case IR_SET_UNION:
        case IR_SET_INTERSECTION:
        case IR_SET_DIFFERENCE:
            return 1;
        case IR_CALL:
            return suru_type_is_reference(own_callee_ret(m, in->target));
        case IR_LOAD:
            return in->target && own_map_get(st, in->target) != OWN_ABSENT;
        case IR_GLOBAL_LOAD:
            return in->target && own_map_get(st, in->target) != OWN_ABSENT;
        case IR_LIST_AT:
        case IR_MAP_GET:
        case IR_SET_AT:
        case IR_MAP_KEY_AT:
            if (suru_type_is_list(in->a_type))
                return suru_type_is_reference(suru_type_element(in->a_type));
            if (suru_type_is_set(in->a_type))
                return suru_type_is_reference(suru_type_element(in->a_type));
            if (suru_type_is_map(in->a_type)) {
                if (in->op == IR_MAP_GET)
                    return suru_type_is_reference(suru_type_value(in->a_type));
                return suru_type_is_reference(suru_type_key(in->a_type));
            }
            return 0;
        default:
            return 0;
    }
}

static int own_state_error(OwnCtx *ctx, const char *cls, const char *what,
                           const char *fn, const char *blk, int line,
                           const char *name, OwnState expected, OwnState actual) {
    return own_fail(ctx, cls,
        "function '%s' block '%s' line %d: %s '%s': expected %s, actual %s",
        fn ? fn : "?", blk ? blk : "?", line, what, name ? name : "?",
        own_state_name(expected), own_state_name(actual));
}

static int own_use_temp(OwnStateMap_unused_placeholder); /* replaced below */
