/*
 * ownership.c - SURU 0.14 compiler ownership verification (C parity pass).
 *
 * Abstract-interprets the existing IR ownership contract without changing
 * SIR 1 or the runtime ABI: reference loads retain (producing a shared
 * owned temp), stores transfer, calls consume caller argument temps, mutators
 * require a detached unique target, and exits must have released owned
 * slots/temps. Mirrored by the SURU ownership units in
 * compiler/selfhost/ownership; canonical classes are compared by
 * tests/ownership.
 */
#include "suru/ir.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Fail-closed verifier allocation wrappers with deterministic failure
 * injection for tests (SURU_VERIFY_FAIL_ALLOC_AFTER=N). Any allocation
 * failure sets own_oom and the verifier rejects with verification-oom. */
static int own_oom = 0;
static long long own_alloc_limit = -2;
static long long own_alloc_count = 0;

static void *own_sys_malloc(size_t n) { return malloc(n); }
static void *own_sys_calloc(size_t n, size_t s) { return calloc(n, s); }
static void *own_sys_realloc(void *p, size_t n) { return realloc(p, n); }

static int own_should_fail_alloc(void) {
    if (own_alloc_limit == -2) {
        const char *e = getenv("SURU_VERIFY_FAIL_ALLOC_AFTER");
        own_alloc_limit = (e && e[0]) ? atoll(e) : -1;
    }
    long long cur = own_alloc_count++;
    if (own_alloc_limit >= 0 && cur >= own_alloc_limit) {
        own_oom = 1;
        return 1;
    }
    return 0;
}

static void *own_xmalloc(size_t n) {
    if (own_should_fail_alloc()) return NULL;
    return own_sys_malloc(n);
}
static void *own_xcalloc(size_t n, size_t s) {
    if (own_should_fail_alloc()) return NULL;
    return own_sys_calloc(n, s);
}
static void *own_xrealloc(void *p, size_t n) {
    if (own_should_fail_alloc()) return NULL;
    return own_sys_realloc(p, n);
}

#define malloc own_xmalloc
#define calloc own_xcalloc
#define realloc own_xrealloc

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
    const char **names;
    int n;
    int cap;
    int *table;
    int nbuckets;
    unsigned char *global_flag;
    const IrModule *m;
    int is_entry;
} OwnSlots;

typedef struct {
    const OwnSlots *slots;
    int max_temp;
    unsigned char *sv;
    unsigned char *tv;
} OwnMap;

typedef struct {
    const char *cls;
    char *msg;
    long long *lastuse;
    const char **origin;
    int max_temp;
    long long stride;
} OwnCtx;

static char *own_strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *r = (char *)own_sys_malloc(n);
    if (r) memcpy(r, s, n);
    return r;
}

static int own_is_global_slot(const IrModule *m, const char *name);

typedef struct {
    const IrOwnershipContract *items;
    int n;
} OwnContracts;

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

static int own_parse_temp(const char *name) {
    if (!name || name[0] != '%' || name[1] != 't') return -1;
    char *end = NULL;
    long t = strtol(name + 2, &end, 10);
    if (!end || *end != '\0' || t < 0 || t > 100000000L) return -1;
    return (int)t;
}

static unsigned int own_hash_str(const char *s) {
    unsigned int h = 2166136261u;
    while (*s) {
        h ^= (unsigned char)*s++;
        h *= 16777619u;
    }
    return h;
}

static void own_slots_init(OwnSlots *s, const IrModule *m, int is_entry) {
    s->names = NULL;
    s->n = 0;
    s->cap = 0;
    s->table = NULL;
    s->nbuckets = 0;
    s->global_flag = NULL;
    s->m = m;
    s->is_entry = is_entry;
}

static void own_slots_free(OwnSlots *s) {
    free(s->names);
    free(s->table);
    free(s->global_flag);
    s->names = NULL;
    s->table = NULL;
    s->global_flag = NULL;
    s->n = 0;
    s->cap = 0;
    s->nbuckets = 0;
}

static void own_slots_add(OwnSlots *s, const char *name) {
    if (!s || !name || !name[0]) return;
    for (int i = 0; i < s->n; i++)
        if (strcmp(s->names[i], name) == 0) return;
    if (s->n == s->cap) {
        int ncap = s->cap ? s->cap * 2 : 16;
        const char **ni = (const char **)realloc(s->names,
            (size_t)ncap * sizeof(const char *));
        if (!ni) return;
        s->names = ni;
        s->cap = ncap;
    }
    s->names[s->n++] = name;
}

static void own_slots_build_hash(OwnSlots *s) {
    int nb = 16;
    while (nb < s->n * 2) nb *= 2;
    int *t = (int *)calloc((size_t)nb, sizeof(int));
    if (!t) return;
    for (int i = 0; i < s->n; i++) {
        unsigned int mask = (unsigned int)(nb - 1);
        unsigned int h = own_hash_str(s->names[i]) & mask;
        while (t[h] != 0) h = (h + 1) & mask;
        t[h] = i + 1;
    }
    s->table = t;
    s->nbuckets = nb;
    s->global_flag = (unsigned char *)calloc((size_t)(s->n > 0 ? s->n : 1), 1);
    if (s->global_flag)
        for (int i = 0; i < s->n; i++)
            s->global_flag[i] = (unsigned char)own_is_global_slot(s->m, s->names[i]);
}

static int own_slots_id(const OwnSlots *s, const char *name) {
    if (!s || !name) return -1;
    if (s->table && s->nbuckets > 0) {
        unsigned int mask = (unsigned int)(s->nbuckets - 1);
        unsigned int h = own_hash_str(name) & mask;
        for (int probe = 0; probe < s->nbuckets; probe++) {
            int idx = s->table[h];
            if (idx == 0) return -1;
            if (strcmp(s->names[idx - 1], name) == 0) return idx - 1;
            h = (h + 1) & mask;
        }
        return -1;
    }
    for (int i = 0; i < s->n; i++)
        if (strcmp(s->names[i], name) == 0) return i;
    return -1;
}

static void own_map_init(OwnMap *m, const OwnSlots *slots, int max_temp) {
    m->slots = slots;
    m->max_temp = max_temp;
    size_t sn = (slots && slots->n > 0) ? (size_t)slots->n : 1;
    size_t tn = (max_temp >= 0) ? (size_t)max_temp + 1 : 1;
    m->sv = (unsigned char *)calloc(sn, 1);
    m->tv = (unsigned char *)calloc(tn, 1);
}

static void own_map_free(OwnMap *m) {
    if (!m) return;
    free(m->sv);
    free(m->tv);
    m->sv = NULL;
    m->tv = NULL;
    m->slots = NULL;
    m->max_temp = -1;
}

static OwnState own_map_get(const OwnMap *m, const char *name) {
    if (!m || !name || !name[0]) return OWN_ABSENT;
    if (name[0] == '%') {
        int t = own_parse_temp(name);
        if (t < 0 || t > m->max_temp || !m->tv) return OWN_ABSENT;
        return (OwnState)m->tv[t];
    }
    int id = own_slots_id(m->slots, name);
    if (id < 0 || !m->sv) return OWN_ABSENT;
    return (OwnState)m->sv[id];
}

static void own_map_set(OwnMap *m, const char *name, OwnState st) {
    if (!m || !name || !name[0]) return;
    if (name[0] == '%') {
        int t = own_parse_temp(name);
        if (t >= 0 && t <= m->max_temp && m->tv)
            m->tv[t] = (unsigned char)st;
        return;
    }
    int id = own_slots_id(m->slots, name);
    if (id >= 0 && m->sv) m->sv[id] = (unsigned char)st;
}

static void own_map_del(OwnMap *m, const char *name) {
    own_map_set(m, name, OWN_ABSENT);
}

static void own_map_copy(OwnMap *dst, const OwnMap *src) {
    if (!src) { own_map_init(dst, NULL, -1); return; }
    own_map_init(dst, src->slots, src->max_temp);
    if (src->sv && dst->sv && src->slots)
        memcpy(dst->sv, src->sv, (size_t)src->slots->n);
    if (src->tv && dst->tv && src->max_temp >= 0)
        memcpy(dst->tv, src->tv, (size_t)src->max_temp + 1);
}

static int own_map_equal(const OwnMap *a, const OwnMap *b) {
    if (!a || !b) return 0;
    if (a->slots != b->slots || a->max_temp != b->max_temp) return 0;
    if (a->slots && a->slots->n > 0 &&
        (!a->sv || !b->sv ||
         memcmp(a->sv, b->sv, (size_t)a->slots->n) != 0)) return 0;
    if (a->max_temp >= 0 &&
        (!a->tv || !b->tv ||
         memcmp(a->tv, b->tv, (size_t)a->max_temp + 1) != 0)) return 0;
    return 1;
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
        ctx->msg = (char *)own_sys_malloc((size_t)n + 1);
        if (ctx->msg) vsnprintf(ctx->msg, (size_t)n + 1, fmt, ap2);
        va_end(ap2);
    }
    return 0;
}

static int own_contract_borrowed(const OwnContracts *c, const char *fn,
                                 int param_index) {
    if (!c || !c->items || !fn) return 0;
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
        if (g->slot) continue; /* exact runtime slot table available */
        if (g->name) {
            const char *dollar = strchr(name, '$');
            if (!dollar) continue;
            char *end = NULL;
            unsigned long idx = strtoul(dollar + 1, &end, 10);
            if (!end || *end != '\0' || idx >= 1000) continue;
            size_t len = (size_t)(dollar - name);
            if (len == strlen(g->name) && strncmp(name, g->name, len) == 0)
                return 1;
        }
    }
    return 0;
}

static SuruType own_global_type(const IrModule *m, const char *name) {
    if (!m || !name) return TYPE_NONE;
    for (int i = 0; i < m->n_globals; i++) {
        const IrGlobal *g = &m->globals[i];
        if (g->slot && strcmp(g->slot, name) == 0) return g->type;
        if (g->slot) continue;
        if (g->name) {
            const char *dollar = strchr(name, '$');
            if (!dollar) continue;
            char *end = NULL;
            unsigned long idx = strtoul(dollar + 1, &end, 10);
            if (!end || *end != '\0' || idx >= 1000) continue;
            size_t len = (size_t)(dollar - name);
            if (len == strlen(g->name) && strncmp(name, g->name, len) == 0)
                return g->type;
        }
    }
    return TYPE_NONE;
}

static int own_global_is_ref(const IrModule *m, const IrInstr *in) {
    if (suru_type_is_reference(in->a_type)) return 1;
    if (in->a_type != TYPE_NONE && in->a_type != TYPE_ERROR) return 0;
    return suru_type_is_reference(own_global_type(m, in->target));
}

static SuruType own_callee_ret(const IrModule *m, const char *callee) {
    if (!m || !callee) return TYPE_NONE;
    for (int i = 0; i < m->n_functions; i++) {
        if (strcmp(m->functions[i].name, callee) == 0)
            return m->functions[i].ret_type;
    }
    return TYPE_NONE;
}

static void own_note_temp(int temp, int *mx) {
    if (temp > *mx) *mx = temp;
}

static void own_max_temp_instr(const IrInstr *in, int *mx) {
    if (in->dest >= 0) own_note_temp(in->dest, mx);
    own_note_temp(in->a_temp, mx);
    own_note_temp(in->b_temp, mx);
    for (int i = 0; i < in->n_args; i++) own_note_temp(in->arg_temps[i], mx);
}

static void own_record_temp_use(long long *last, int max_temp, int temp,
                                long long pos) {
    if (last && temp >= 0 && temp <= max_temp) last[temp] = pos;
}

static void own_record_uses(const IrInstr *in, long long *last, int max_temp,
                            long long pos) {
    own_record_temp_use(last, max_temp, in->a_temp, pos);
    own_record_temp_use(last, max_temp, in->b_temp, pos);
    for (int i = 0; i < in->n_args; i++)
        own_record_temp_use(last, max_temp, in->arg_temps[i], pos);
}

static void own_prune_one(OwnMap *st, const OwnCtx *ctx, int temp,
                          long long pos) {
    if (!st || !ctx || !ctx->lastuse || temp < 0 || temp > ctx->max_temp)
        return;
    if (ctx->lastuse[temp] < 0 || ctx->lastuse[temp] > pos) return;
    char name[32];
    own_temp_name(temp, name);
    OwnState state = own_map_get(st, name);
    if (state == OWN_RELEASED || state == OWN_TRANSFERRED ||
        state == OWN_UNKNOWN || state == OWN_INVALID)
        own_map_del(st, name);
}

static void own_prune_used(OwnMap *st, const OwnCtx *ctx, const IrInstr *in,
                           long long pos) {
    if (!st || !ctx || !ctx->lastuse) return;
    own_prune_one(st, ctx, in->a_temp, pos);
    own_prune_one(st, ctx, in->b_temp, pos);
    for (int i = 0; i < in->n_args; i++)
        own_prune_one(st, ctx, in->arg_temps[i], pos);
}

static const char *own_temp_origin(const OwnCtx *ctx, int temp) {
    if (!ctx || !ctx->origin || temp < 0 || temp > ctx->max_temp) return NULL;
    return ctx->origin[temp];
}

static int own_live_loaded_from(const OwnMap *st, const OwnCtx *ctx,
                                const char *slot) {
    if (!st || !st->tv || !ctx || !ctx->origin) return 0;
    for (int t = 0; t <= st->max_temp; t++) {
        OwnState s = (OwnState)st->tv[t];
        if (s != OWN_OWNED && s != OWN_SHARED && s != OWN_BORROWED) continue;
        const char *origin = own_temp_origin(ctx, t);
        if (origin && strcmp(origin, slot) == 0) return 1;
    }
    return 0;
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
        case IR_GLOBAL_LOAD:
            return in->target && own_map_get(st, in->target) != OWN_ABSENT;
        case IR_LIST_AT:
        case IR_SET_AT:
        case IR_MAP_GET:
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

static int own_consume_temp(OwnMap *st, int temp, OwnState new_st, int strict,
                            OwnCtx *ctx, const char *fn, const char *blk,
                            int line, const char *what) {
    if (temp < 0) return 1;
    char name[32];
    own_temp_name(temp, name);
    OwnState old = own_map_get(st, name);
    if (old == OWN_ABSENT) return 1; /* scalar / unmanaged */
    const char *cls = NULL;
    switch (old) {
        case OWN_OWNED:
        case OWN_SHARED:
            own_map_set(st, name, new_st);
            return 1;
        case OWN_BORROWED:
            cls = "release-of-borrowed";
            break;
        case OWN_RELEASED:
            cls = "use-after-release";
            break;
        case OWN_TRANSFERRED:
            cls = "use-after-transfer";
            break;
        case OWN_UNINITIALIZED:
            cls = "use-of-uninitialized";
            break;
        case OWN_INVALID:
        case OWN_UNKNOWN:
        default:
            cls = "unknown-ownership";
            break;
    }
    if (strict) {
        own_fail(ctx, cls,
            "function '%s' block '%s' line %d: %s '%s': expected owned/shared, actual %s",
            fn ? fn : "?", blk ? blk : "?", line, what, name, own_state_name(old));
    }
    own_map_set(st, name, new_st);
    return strict ? 0 : 1;
}

static int own_consume_operands(OwnMap *st, const IrInstr *in, int strict,
                                OwnCtx *ctx, const char *fn, const char *blk) {
    if (in->a_temp >= 0 &&
        !own_consume_temp(st, in->a_temp, OWN_RELEASED, strict, ctx, fn, blk,
                          in->line, "operand"))
        return 0;
    if (in->b_temp >= 0 &&
        !own_consume_temp(st, in->b_temp, OWN_RELEASED, strict, ctx, fn, blk,
                          in->line, "operand"))
        return 0;
    for (int i = 0; i < in->n_args; i++) {
        if (!own_consume_temp(st, in->arg_temps[i], OWN_RELEASED, strict, ctx,
                              fn, blk, in->line, "argument"))
            return 0;
    }
    return 1;
}

static int own_check_cleanup(const IrModule *m, const IrFunction *fn,
                             const OwnMap *st, int is_entry, int strict,
                             OwnCtx *ctx, const char *blk, int line) {
    (void)m;
    if (st->slots) {
        for (int i = 0; i < st->slots->n; i++) {
            const char *name = st->slots->names[i];
            OwnState s = (OwnState)st->sv[i];
            if (s == OWN_INVALID || s == OWN_UNKNOWN) {
                if (strict && !own_fail(ctx, "unknown-ownership",
                        "function '%s' block '%s' line %d: location '%s' has %s ownership",
                        fn->name, blk ? blk : "?", line, name, own_state_name(s)))
                    return 0;
                continue;
            }
            if (!is_entry && st->slots->global_flag &&
                st->slots->global_flag[i]) continue;
            if (s == OWN_OWNED || s == OWN_SHARED) {
                if (strict && !own_fail(ctx, "missing-cleanup",
                        "function '%s' block '%s' line %d: slot '%s' still %s at exit",
                        fn->name, blk ? blk : "?", line, name, own_state_name(s)))
                    return 0;
            }
        }
    }
    if (st->tv) {
        for (int t = 0; t <= st->max_temp; t++) {
            OwnState s = (OwnState)st->tv[t];
            if (s == OWN_INVALID || s == OWN_UNKNOWN) {
                char tname[32];
                own_temp_name(t, tname);
                if (strict && !own_fail(ctx, "unknown-ownership",
                        "function '%s' block '%s' line %d: location '%s' has %s ownership",
                        fn->name, blk ? blk : "?", line, tname, own_state_name(s)))
                    return 0;
                continue;
            }
            if (s == OWN_OWNED || s == OWN_SHARED) {
                char tname[32];
                own_temp_name(t, tname);
                if (strict && !own_fail(ctx, "missing-cleanup",
                        "function '%s' block '%s' line %d: temporary '%s' still %s at exit",
                        fn->name, blk ? blk : "?", line, tname, own_state_name(s)))
                    return 0;
            }
        }
    }
    return 1;
}

static int own_process_instr(const IrModule *m, const IrFunction *fn,
                             const IrBlock *blk, const IrInstr *in, OwnMap *st,
                             int is_entry, const OwnContracts *ctr, int strict,
                             OwnCtx *ctx) {
    const char *fname = fn ? fn->name : "?";
    const char *blabel = blk ? blk->label : "?";
    const char *what = "location";

    switch (in->op) {
        case IR_FAIL_WITH:
            return 2; /* diverging: process termination, no unwind obligation */

        case IR_RET: {
            int ret_borrowed = own_contract_borrowed(ctr, fn->name, -1);
            if (in->a_temp >= 0) {
                char tname[32];
                own_temp_name(in->a_temp, tname);
                OwnState s = own_map_get(st, tname);
                if (s == OWN_ABSENT) {
                    if (suru_type_is_reference(fn->ret_type)) {
                        if (strict && !own_fail(ctx, "invalid-return-ownership",
                                "function '%s' block '%s' line %d: returns reference without an owned temporary",
                                fname, blabel, in->line))
                            return 0;
                    }
                } else if (ret_borrowed) {
                    if (s != OWN_BORROWED) {
                        if (strict && !own_fail(ctx, "invalid-return-ownership",
                                "function '%s' block '%s' line %d: borrowed-return contract requires borrowed '%s', actual %s",
                                fname, blabel, in->line, tname, own_state_name(s)))
                            return 0;
                    }
                } else if (s == OWN_OWNED || s == OWN_SHARED) {
                    own_map_set(st, tname, OWN_TRANSFERRED);
                } else {
                    const char *cls = s == OWN_BORROWED ? "invalid-return-ownership"
                                    : s == OWN_RELEASED ? "use-after-release"
                                    : s == OWN_TRANSFERRED ? "use-after-transfer"
                                    : s == OWN_UNINITIALIZED ? "use-of-uninitialized"
                                    : "unknown-ownership";
                    if (strict && !own_fail(ctx, cls,
                            "function '%s' block '%s' line %d: return temporary '%s' is %s",
                            fname, blabel, in->line, tname, own_state_name(s)))
                        return 0;
                }
            } else if (suru_type_is_reference(fn->ret_type)) {
                if (strict && !own_fail(ctx, "invalid-return-ownership",
                        "function '%s' block '%s' line %d: reference return has no value",
                        fname, blabel, in->line))
                    return 0;
            }
            return own_check_cleanup(m, fn, st, is_entry, strict, ctx,
                                     blabel, in->line);
        }

        case IR_UNREACHABLE:
            return own_check_cleanup(m, fn, st, is_entry, strict, ctx,
                                     blabel, in->line);

        case IR_LOAD: {
            if (!own_dest_is_ref(m, in, st)) return 1;
            const char *slot = in->target ? in->target : "";
            OwnState s = own_map_get(st, slot);
            char dname[32];
            own_temp_name(in->dest, dname);
            if (s == OWN_ABSENT) {
                if (strict && !own_fail(ctx, "use-of-uninitialized",
                        "function '%s' block '%s' line %d: load from uninitialized slot '%s'",
                        fname, blabel, in->line, slot))
                    return 0;
                own_map_set(st, dname, OWN_OWNED);
                return strict ? 0 : 1;
            }
            if (s == OWN_BORROWED) {
                own_map_set(st, dname, OWN_BORROWED);
                return 1;
            }
            if (s == OWN_OWNED || s == OWN_SHARED) {
                own_map_set(st, dname, OWN_OWNED);
                return 1;
            }
            const char *cls = s == OWN_RELEASED ? "use-after-release"
                            : s == OWN_TRANSFERRED ? "use-after-transfer"
                            : s == OWN_UNINITIALIZED ? "use-of-uninitialized"
                            : "unknown-ownership";
            own_map_set(st, dname, OWN_UNKNOWN);
            return strict ? own_fail(ctx, cls,
                "function '%s' block '%s' line %d: load from slot '%s' in state %s",
                fname, blabel, in->line, slot, own_state_name(s)) : 1;
        }

        case IR_STORE: {
            const char *slot = in->target ? in->target : "";
            if (in->a_temp < 0) return 1;
            char sname[32];
            own_temp_name(in->a_temp, sname);
            OwnState src = own_map_get(st, sname);
            if (src == OWN_ABSENT) return 1; /* scalar store */
            OwnState old = own_map_get(st, slot);
            if (old == OWN_BORROWED) {
                if (strict && !own_fail(ctx, "release-of-borrowed",
                        "function '%s' block '%s' line %d: assignment to borrowed slot '%s'",
                        fname, blabel, in->line, slot))
                    return 0;
            }
            if (!own_consume_temp(st, in->a_temp, OWN_TRANSFERRED, strict, ctx,
                                  fname, blabel, in->line, "stored value"))
                return 0;
            const char *origin = own_temp_origin(ctx, in->a_temp);
            if (origin && strcmp(origin, slot) != 0) {
                OwnState os = own_map_get(st, origin);
                if (os != OWN_ABSENT) own_map_set(st, origin, OWN_SHARED);
                own_map_set(st, slot, OWN_SHARED);
            } else {
                own_map_set(st, slot, src);
            }
            return 1;
        }

        case IR_GLOBAL_LOAD: {
            if (!own_dest_is_ref(m, in, st)) return 1;
            const char *slot = in->target ? in->target : "";
            OwnState s = own_map_get(st, slot);
            if (s == OWN_ABSENT) {
                if (is_entry) {
                    if (strict && !own_fail(ctx, "use-of-uninitialized",
                            "function '%s' block '%s' line %d: load from uninitialized global '%s'",
                            fname, blabel, in->line, slot))
                        return 0;
                    own_map_set(st, slot, OWN_OWNED);
                    s = OWN_OWNED;
                } else {
                    own_map_set(st, slot, OWN_OWNED);
                    s = OWN_OWNED;
                }
            }
            char dname[32];
            own_temp_name(in->dest, dname);
            if (s == OWN_BORROWED) {
                own_map_set(st, dname, OWN_BORROWED);
                return 1;
            }
            if (s == OWN_OWNED || s == OWN_SHARED) {
                own_map_set(st, dname, OWN_OWNED);
                return 1;
            }
            const char *cls = s == OWN_RELEASED ? "use-after-release"
                            : s == OWN_TRANSFERRED ? "use-after-transfer"
                            : s == OWN_UNINITIALIZED ? "use-of-uninitialized"
                            : "unknown-ownership";
            own_map_set(st, dname, OWN_UNKNOWN);
            return strict ? own_fail(ctx, cls,
                "function '%s' block '%s' line %d: global load from '%s' in state %s",
                fname, blabel, in->line, slot, own_state_name(s)) : 1;
        }

        case IR_GLOBAL_INIT: {
            if (!own_global_is_ref(m, in)) return 1;
            const char *slot = in->target ? in->target : "";
            OwnState old = own_map_get(st, slot);
            if (old == OWN_BORROWED) {
                if (strict && !own_fail(ctx, "release-of-borrowed",
                        "function '%s' block '%s' line %d: reinitialization of borrowed global '%s'",
                        fname, blabel, in->line, slot))
                    return 0;
            } else if (old == OWN_TRANSFERRED || old == OWN_INVALID ||
                       old == OWN_UNKNOWN) {
                if (strict && !own_fail(ctx, "invalid-global-state",
                        "function '%s' block '%s' line %d: global '%s' initialized while %s",
                        fname, blabel, in->line, slot, own_state_name(old)))
                    return 0;
            }
            if (in->a_temp >= 0) {
            char sname[32];
            own_temp_name(in->a_temp, sname);
            OwnState src = own_map_get(st, sname);
            if (src != OWN_ABSENT) {
                    if (!own_consume_temp(st, in->a_temp, OWN_TRANSFERRED,
                                          strict, ctx, fname, blabel, in->line,
                                          "global initializer"))
                        return 0;
                    const char *origin = own_temp_origin(ctx, in->a_temp);
                    if (origin && strcmp(origin, slot) != 0) {
                        OwnState os = own_map_get(st, origin);
                        if (os != OWN_ABSENT) own_map_set(st, origin, OWN_SHARED);
                        own_map_set(st, slot, OWN_SHARED);
                    } else {
                        own_map_set(st, slot, src == OWN_SHARED ? OWN_SHARED : OWN_OWNED);
                    }
            } else {
                /* Immediate literal initializer: backend creates a temporary
                 * initializer; ownership is consumed by global.init. */
                own_map_set(st, slot, OWN_OWNED);
            }
        } else {
            own_map_set(st, slot, OWN_OWNED);
        }
        return 1;
    }

        case IR_GLOBAL_STORE: {
            if (!own_global_is_ref(m, in)) return 1;
            const char *slot = in->target ? in->target : "";
            OwnState old = own_map_get(st, slot);
            if (old == OWN_ABSENT) {
                if (is_entry) {
                    if (strict && !own_fail(ctx, "invalid-global-state",
                            "function '%s' block '%s' line %d: store to uninitialized global '%s'",
                            fname, blabel, in->line, slot))
                        return 0;
                } else {
                    old = OWN_OWNED;
                    own_map_set(st, slot, old);
                }
            }
            if (old == OWN_BORROWED) {
                if (strict && !own_fail(ctx, "release-of-borrowed",
                        "function '%s' block '%s' line %d: store to borrowed global '%s'",
                        fname, blabel, in->line, slot))
                    return 0;
            } else if (old == OWN_RELEASED || old == OWN_UNINITIALIZED ||
                       old == OWN_TRANSFERRED || old == OWN_INVALID ||
                       old == OWN_UNKNOWN) {
                if (strict && !own_fail(ctx, "invalid-global-state",
                        "function '%s' block '%s' line %d: store to global '%s' in state %s",
                        fname, blabel, in->line, slot, own_state_name(old)))
                    return 0;
            }
            if (in->a_temp >= 0) {
                char sname[32];
                own_temp_name(in->a_temp, sname);
                OwnState src = own_map_get(st, sname);
                if (src != OWN_ABSENT) {
                    if (!own_consume_temp(st, in->a_temp, OWN_TRANSFERRED,
                                          strict, ctx, fname, blabel, in->line,
                                          "global value"))
                        return 0;
                    const char *origin = own_temp_origin(ctx, in->a_temp);
                    if (origin && strcmp(origin, slot) != 0) {
                        OwnState os = own_map_get(st, origin);
                        if (os != OWN_ABSENT) own_map_set(st, origin, OWN_SHARED);
                        own_map_set(st, slot, OWN_SHARED);
                    } else {
                        own_map_set(st, slot, src == OWN_SHARED ? OWN_SHARED : OWN_OWNED);
                    }
                } else {
                    own_map_set(st, slot, OWN_OWNED);
                }
            } else {
                own_map_set(st, slot, OWN_OWNED);
            }
            return 1;
        }

        case IR_COLLECTION_RELEASE: {
            const char *slot = in->target ? in->target : "";
            if (!is_entry && own_is_global_slot(m, slot)) {
                return strict ? own_fail(ctx, "invalid-global-release",
                    "function '%s' block '%s' line %d: release of global '%s' outside entry",
                    fname, blabel, in->line, slot) : 1;
            }
            OwnState s = own_map_get(st, slot);
            if (s == OWN_ABSENT) {
                if (strict && !own_fail(ctx, "release-of-uninitialized",
                        "function '%s' block '%s' line %d: release of uninitialized slot '%s'",
                        fname, blabel, in->line, slot))
                    return 0;
                own_map_set(st, slot, OWN_RELEASED);
                return strict ? 0 : 1;
            }
            if (s == OWN_OWNED || s == OWN_SHARED) {
                own_map_set(st, slot, OWN_RELEASED);
                return 1;
            }
            const char *cls = s == OWN_RELEASED ? "double-release"
                            : s == OWN_BORROWED ? "release-of-borrowed"
                            : s == OWN_TRANSFERRED ? "use-after-transfer"
                            : s == OWN_UNINITIALIZED ? "release-of-uninitialized"
                            : "unknown-ownership";
            own_map_set(st, slot, OWN_RELEASED);
            return strict ? own_fail(ctx, cls,
                "function '%s' block '%s' line %d: release of slot '%s' in state %s",
                fname, blabel, in->line, slot, own_state_name(s)) : 1;
        }

        case IR_COLLECTION_DETACH: {
            const char *slot = in->target ? in->target : "";
            OwnState s = own_map_get(st, slot);
            if (s == OWN_ABSENT && !is_entry && own_is_global_slot(m, slot)) {
                s = OWN_OWNED;
                own_map_set(st, slot, s);
            }
            if (s == OWN_OWNED || s == OWN_SHARED) {
                own_map_set(st, slot, OWN_OWNED);
                return 1;
            }
            const char *cls = s == OWN_ABSENT ? "use-of-uninitialized"
                            : s == OWN_RELEASED ? "use-after-release"
                            : s == OWN_BORROWED ? "mutation-of-borrowed"
                            : s == OWN_TRANSFERRED ? "use-after-transfer"
                            : s == OWN_UNINITIALIZED ? "use-of-uninitialized"
                            : "unknown-ownership";
            if (strict && !own_fail(ctx, cls,
                    "function '%s' block '%s' line %d: detach of slot '%s' in state %s",
                    fname, blabel, in->line, slot, own_state_name(s)))
                return 0;
            own_map_set(st, slot, OWN_OWNED);
            return strict ? 0 : 1;
        }

        case IR_LIST_APPEND:
        case IR_LIST_REPLACE:
        case IR_LIST_REMOVE:
        case IR_MAP_INSERT:
        case IR_MAP_REPLACE:
        case IR_MAP_REMOVE:
        case IR_SET_ADD:
        case IR_SET_DISCARD: {
            const char *slot = in->target ? in->target : "";
            OwnState s = own_map_get(st, slot);
            if (s == OWN_ABSENT && !is_entry && own_is_global_slot(m, slot)) {
                s = OWN_OWNED;
                own_map_set(st, slot, s);
            }
            if (s == OWN_OWNED && own_live_loaded_from(st, ctx, slot))
                s = OWN_SHARED;
            if (s != OWN_OWNED) {
                const char *cls = s == OWN_ABSENT ? "use-of-uninitialized"
                                : s == OWN_SHARED ? "mutation-of-shared"
                                : s == OWN_BORROWED ? "mutation-of-borrowed"
                                : s == OWN_RELEASED ? "use-after-release"
                                : s == OWN_TRANSFERRED ? "use-after-transfer"
                                : s == OWN_UNINITIALIZED ? "use-of-uninitialized"
                                : "unknown-ownership";
                if (strict && !own_fail(ctx, cls,
                        "function '%s' block '%s' line %d: mutation of slot '%s' in state %s (requires detached owned)",
                        fname, blabel, in->line, slot, own_state_name(s)))
                    return 0;
            }
            if (!own_consume_operands(st, in, strict, ctx, fname, blabel))
                return 0;
            return 1;
        }

        case IR_CALL: {
            if (!own_consume_operands(st, in, strict, ctx, fname, blabel))
                return 0;
            SuruType rt = own_callee_ret(m, in->target);
            int ret_ref = suru_type_is_reference(rt) ||
                          (in->dest >= 0 && own_dest_is_ref(m, in, st));
            if (in->dest >= 0) {
                if (ret_ref) {
                    char dname[32];
                    own_temp_name(in->dest, dname);
                    OwnState ds = own_contract_borrowed(ctr, in->target, -1)
                                      ? OWN_BORROWED : OWN_OWNED;
                    own_map_set(st, dname, ds);
                }
            } else if (suru_type_is_reference(rt)) {
                if (strict && !own_fail(ctx, "missing-cleanup",
                        "function '%s' block '%s' line %d: reference result of call to '%s' is discarded without release",
                        fname, blabel, in->line,
                        in->target ? in->target : "?"))
                    return 0;
            }
            return 1;
        }

        default: {
            int dref = own_dest_is_ref(m, in, st);
            if (!own_consume_operands(st, in, strict, ctx, fname, blabel))
                return 0;
            if (dref) {
                char dname[32];
                own_temp_name(in->dest, dname);
                own_map_set(st, dname, OWN_OWNED);
            }
            return 1;
        }
    }
    (void)what;
}

static int own_block_exec(const IrModule *m, const IrFunction *fn,
                          const IrBlock *blk, int bi, OwnMap *st, int is_entry,
                          const OwnContracts *ctr, int strict, OwnCtx *ctx,
                          int *diverged) {
    if (diverged) *diverged = 0;
    for (int k = 0; k < blk->n_instrs; k++) {
        int rc = own_process_instr(m, fn, blk, &blk->instrs[k], st, is_entry,
                                   ctr, strict, ctx);
        if (rc == 0) return 0;
        if (rc == 2) {
            if (diverged) *diverged = 1;
            return 1;
        }
        if (ctx->lastuse)
            own_prune_used(st, ctx, &blk->instrs[k],
                           ctx->stride * (long long)bi + k);
    }
    return 1;
}

static int own_block_index(const IrFunction *fn, const char *label) {
    if (!label) return -1;
    for (int i = 0; i < fn->n_blocks; i++) {
        if (fn->blocks[i].label && strcmp(fn->blocks[i].label, label) == 0)
            return i;
    }
    return -1;
}

/* 1 when the target block releases or detaches `name` before any other
 * instruction touches the slot. Such a block consumes a conditionally owned
 * value: joining an owned path with an absent path yields owned, and the
 * release executes once. Optimized loops whose unreachable back edge was
 * removed lose their loop-region flag, so this preserves the same join
 * decision as the unoptimized loop-exit merge. */
static int own_block_releases_before_use(const IrFunction *fn,
                                         const char *label, const char *name) {
    if (!name) return 0;
    int bi = own_block_index(fn, label);
    if (bi < 0) return 0;
    const IrBlock *blk = &fn->blocks[bi];
    for (int k = 0; k < blk->n_instrs; k++) {
        const IrInstr *in = &blk->instrs[k];
        if (!in->target || strcmp(in->target, name) != 0) continue;
        if (in->op == IR_COLLECTION_RELEASE || in->op == IR_COLLECTION_DETACH)
            return 1;
        return 0;
    }
    return 0;
}

static int own_join_state(OwnState a, OwnState b, int allow_absent_owned,
                          OwnState *out) {
    if (a == b) { *out = a; return 1; }
    if (allow_absent_owned) {
        /* Loop bodies/headers may be re-entered or first entered with a
         * null-initialized slot dead on one edge and live on another; the
         * body overwrites before use. */
        int dead_a = (a == OWN_ABSENT || a == OWN_UNINITIALIZED ||
                      a == OWN_RELEASED);
        int dead_b = (b == OWN_ABSENT || b == OWN_UNINITIALIZED ||
                      b == OWN_RELEASED);
        if (dead_a && (b == OWN_OWNED || b == OWN_SHARED)) {
            *out = b;
            return 1;
        }
        if (dead_b && (a == OWN_OWNED || a == OWN_SHARED)) {
            *out = a;
            return 1;
        }
    }
    int da = (a == OWN_ABSENT || a == OWN_UNINITIALIZED || a == OWN_RELEASED);
    int db = (b == OWN_ABSENT || b == OWN_UNINITIALIZED || b == OWN_RELEASED);
    if (da && db) {
        if (a == OWN_RELEASED || b == OWN_RELEASED) *out = OWN_RELEASED;
        else if (a == OWN_UNINITIALIZED || b == OWN_UNINITIALIZED) *out = OWN_UNINITIALIZED;
        else *out = OWN_ABSENT;
        return 1;
    }
    if ((a == OWN_OWNED && b == OWN_SHARED) ||
        (a == OWN_SHARED && b == OWN_OWNED)) {
        *out = OWN_SHARED;
        return 1;
    }
    return 0;
}

static int own_join_maps(const IrFunction *fn, OwnMap *dst, const OwnMap *src,
                         const char *target_label, const char *source_label,
                         int loop_region, const OwnMap *initial,
                         OwnCtx *ctx, int *changed) {
    OwnMap merged;
    own_map_init(&merged, dst->slots, dst->max_temp);
    if (own_oom) return own_fail(ctx, "verification-oom",
        "function '%s': allocation failed during ownership join", fn->name);
    const OwnSlots *slots = dst->slots;
    if (slots) {
        for (int i = 0; i < slots->n; i++) {
            const char *name = slots->names[i];
            OwnState ds = (OwnState)dst->sv[i];
            OwnState ss = (OwnState)src->sv[i];
            if (!slots->is_entry && slots->global_flag &&
                slots->global_flag[i]) {
                if (ds == OWN_ABSENT) ds = OWN_OWNED;
                if (ss == OWN_ABSENT) ss = OWN_OWNED;
            }
            OwnState init_st = initial ? (OwnState)initial->sv[i] : OWN_ABSENT;
            int allow = loop_region && (init_st == OWN_ABSENT ||
                init_st == OWN_UNINITIALIZED || init_st == OWN_RELEASED);
            if (!allow &&
                own_block_releases_before_use(fn, target_label, name))
                allow = 1;
            OwnState joined;
            if (!own_join_state(ds, ss, allow, &joined)) {
                own_map_free(&merged);
                return own_fail(ctx,
                    loop_region ? "loop-ownership-mismatch" : "ownership-join-mismatch",
                    "function '%s' join at '%s' from '%s': incompatible state for '%s' (%s vs %s)",
                    fn->name, target_label, source_label, name,
                    own_state_name(ds), own_state_name(ss));
            }
            merged.sv[i] = (unsigned char)joined;
        }
    }
    for (int t = 0; t <= dst->max_temp; t++) {
        OwnState ds = (OwnState)dst->tv[t];
        OwnState ss = (OwnState)src->tv[t];
        if (loop_region) {
            merged.tv[t] = (unsigned char)ds;
            continue;
        }
        OwnState joined;
        if (!own_join_state(ds, ss, 0, &joined)) {
            char tname[32];
            own_temp_name(t, tname);
            own_map_free(&merged);
            return own_fail(ctx, "ownership-join-mismatch",
                "function '%s' join at '%s' from '%s': incompatible state for '%s' (%s vs %s)",
                fn->name, target_label, source_label, tname,
                own_state_name(ds), own_state_name(ss));
        }
        merged.tv[t] = (unsigned char)joined;
    }
    if (changed) *changed = !own_map_equal(dst, &merged);
    own_map_free(dst);
    *dst = merged;
    return 1;
}

static void own_collect_slots(OwnSlots *slots, const IrFunction *fn) {
    for (int p = 0; p < fn->n_params; p++)
        own_slots_add(slots, fn->params[p].name);
    for (int g = 0; g < slots->m->n_globals; g++)
        if (slots->m->globals[g].slot)
            own_slots_add(slots, slots->m->globals[g].slot);
    for (int bi = 0; bi < fn->n_blocks; bi++) {
        const IrBlock *b = &fn->blocks[bi];
        for (int k = 0; k < b->n_instrs; k++) {
            const IrInstr *in = &b->instrs[k];
            switch (in->op) {
                case IR_LOAD:
                case IR_STORE:
                case IR_GLOBAL_LOAD:
                case IR_GLOBAL_INIT:
                case IR_GLOBAL_STORE:
                case IR_COLLECTION_RELEASE:
                case IR_COLLECTION_DETACH:
                case IR_LIST_APPEND:
                case IR_LIST_REPLACE:
                case IR_LIST_REMOVE:
                case IR_MAP_INSERT:
                case IR_MAP_REPLACE:
                case IR_MAP_REMOVE:
                case IR_SET_ADD:
                case IR_SET_DISCARD:
                    if (in->target) own_slots_add(slots, in->target);
                    break;
                default:
                    break;
            }
        }
    }
}

static int own_analyze_function(const IrModule *m, const IrFunction *fn,
                                const OwnContracts *ctr, OwnCtx *ctx) {
    int nb = fn->n_blocks;
    if (nb <= 0) return 1;
    OwnMap *ins = (OwnMap *)calloc((size_t)nb, sizeof(OwnMap));
    OwnMap *initial = (OwnMap *)calloc((size_t)nb, sizeof(OwnMap));
    int *reach = (int *)calloc((size_t)nb, sizeof(int));
    int *loop_header = (int *)calloc((size_t)nb, sizeof(int));
    int *loop_related = (int *)calloc((size_t)nb, sizeof(int));
    OwnSlots slots;
    own_slots_init(&slots, m, 0);
    if (!ins || !initial || !reach || !loop_header || !loop_related) {
        free(ins); free(initial); free(reach); free(loop_header); free(loop_related);
        return own_fail(ctx, "verification-oom",
                        "function '%s': out of memory during ownership analysis",
                        fn->name);
    }
    for (int bi = 0; bi < nb; bi++) {
        const IrBlock *b = &fn->blocks[bi];
        if (b->n_instrs <= 0) continue;
        const IrInstr *last = &b->instrs[b->n_instrs - 1];
        if (last->op == IR_BR) {
            int t = own_block_index(fn, last->target);
            if (t >= 0 && t <= bi) loop_header[t] = 1;
        } else if (last->op == IR_BR_COND) {
            int t = own_block_index(fn, last->target);
            int t2 = own_block_index(fn, last->target2);
            if (t >= 0 && t <= bi) loop_header[t] = 1;
            if (t2 >= 0 && t2 <= bi) loop_header[t2] = 1;
        }
    }
    for (int bi = 0; bi < nb; bi++) loop_related[bi] = loop_header[bi];
    int rel_changed = 1;
    while (rel_changed) {
        rel_changed = 0;
        for (int bi = 0; bi < nb; bi++) {
            if (!loop_related[bi]) continue;
            const IrBlock *b = &fn->blocks[bi];
            if (b->n_instrs <= 0) continue;
            const IrInstr *last = &b->instrs[b->n_instrs - 1];
            int t = -1, t2 = -1;
            if (last->op == IR_BR) t = own_block_index(fn, last->target);
            else if (last->op == IR_BR_COND) {
                t = own_block_index(fn, last->target);
                t2 = own_block_index(fn, last->target2);
            }
            if (t >= 0 && !loop_related[t]) { loop_related[t] = 1; rel_changed = 1; }
            if (t2 >= 0 && !loop_related[t2]) { loop_related[t2] = 1; rel_changed = 1; }
        }
    }
    int entry = own_block_index(fn, "entry");
    if (entry < 0) entry = 0;
    int is_entry = strcmp(fn->name, "_suru_entry") == 0;
    slots.is_entry = is_entry;
    own_collect_slots(&slots, fn);
    own_slots_build_hash(&slots);
    if (own_oom) {
        own_fail(ctx, "verification-oom",
                 "function '%s': allocation failed during ownership analysis", fn->name);
        goto fail;
    }
    /* Precompute last-use positions so consumed SSA temporaries can be
     * pruned from live state maps (bounds per-block state size). */
    int max_temp = -1;
    long long stride = 1;
    for (int bi = 0; bi < nb; bi++) {
        const IrBlock *b = &fn->blocks[bi];
        if ((long long)b->n_instrs + 1 > stride) stride = (long long)b->n_instrs + 1;
        for (int k = 0; k < b->n_instrs; k++) own_max_temp_instr(&b->instrs[k], &max_temp);
    }
    long long *lastuse = NULL;
    if (max_temp >= 0) {
        lastuse = (long long *)malloc((size_t)(max_temp + 1) * sizeof(long long));
        if (!lastuse) {
            own_fail(ctx, "verification-oom",
                     "function '%s': out of memory during ownership analysis",
                     fn->name);
            ctx->lastuse = NULL;
            ctx->max_temp = -1;
            ctx->stride = 1;
            goto fail;
        }
        for (int t = 0; t <= max_temp; t++) lastuse[t] = -1;
        for (int bi = 0; bi < nb; bi++) {
            const IrBlock *b = &fn->blocks[bi];
            for (int k = 0; k < b->n_instrs; k++)
                own_record_uses(&b->instrs[k], lastuse, max_temp,
                                stride * (long long)bi + k);
        }
        const char **origin = (const char **)calloc((size_t)max_temp + 1,
                                                    sizeof(const char *));
        if (!origin) {
            free(lastuse);
            ctx->lastuse = NULL;
            ctx->max_temp = -1;
            ctx->stride = 1;
            own_fail(ctx, "verification-oom",
                     "function '%s': out of memory during ownership analysis",
                     fn->name);
            goto fail;
        }
        for (int bi = 0; bi < nb; bi++) {
            const IrBlock *b = &fn->blocks[bi];
            for (int k = 0; k < b->n_instrs; k++) {
                const IrInstr *ix = &b->instrs[k];
                if ((ix->op == IR_LOAD || ix->op == IR_GLOBAL_LOAD) &&
                    ix->dest >= 0 && ix->dest <= max_temp && ix->target)
                    origin[ix->dest] = ix->target;
            }
        }
        ctx->origin = origin;
    }
    ctx->lastuse = lastuse;
    ctx->max_temp = max_temp;
    ctx->stride = stride;
    for (int i = 0; i < nb; i++) {
        own_map_init(&ins[i], &slots, max_temp);
        own_map_init(&initial[i], &slots, max_temp);
    }
    if (own_oom) {
        own_fail(ctx, "verification-oom",
                 "function '%s': allocation failed during ownership analysis", fn->name);
        goto fail;
    }
    for (int p = 0; p < fn->n_params; p++) {
        if (suru_type_is_reference(fn->params[p].type)) {
            OwnState ps = own_contract_borrowed(ctr, fn->name, p)
                              ? OWN_BORROWED : OWN_OWNED;
            own_map_set(&ins[entry], fn->params[p].name, ps);
        }
    }
    if (!is_entry) {
        for (int g = 0; g < m->n_globals; g++) {
            if (m->globals[g].slot &&
                suru_type_is_reference(m->globals[g].type))
                own_map_set(&ins[entry], m->globals[g].slot, OWN_OWNED);
        }
    }
    reach[entry] = 1;
    own_map_free(&initial[entry]);
    own_map_copy(&initial[entry], &ins[entry]);

    int changed = 1;
    int iters = 0;
    int maxit = nb * 8 + 32;
    while (changed && iters < maxit) {
        changed = 0;
        iters++;
        for (int bi = 0; bi < nb; bi++) {
            if (!reach[bi]) continue;
            OwnMap cur;
            own_map_copy(&cur, &ins[bi]);
            if (own_oom) {
                own_map_free(&cur);
                own_fail(ctx, "verification-oom",
                         "function '%s': allocation failed during ownership analysis", fn->name);
                goto fail;
            }
            int diverged = 0;
            if (!own_block_exec(m, fn, &fn->blocks[bi], bi, &cur, is_entry, ctr,
                                0, ctx, &diverged)) {
                own_map_free(&cur);
                goto fail;
            }
            if (!diverged && fn->blocks[bi].n_instrs > 0) {
                const IrInstr *last =
                    &fn->blocks[bi].instrs[fn->blocks[bi].n_instrs - 1];
                int targets[2];
                int nt = 0;
                if (last->op == IR_BR) {
                    targets[0] = own_block_index(fn, last->target);
                    nt = 1;
                } else if (last->op == IR_BR_COND) {
                    targets[0] = own_block_index(fn, last->target);
                    targets[1] = own_block_index(fn, last->target2);
                    nt = 2;
                }
                for (int ti = 0; ti < nt; ti++) {
                    int t = targets[ti];
                    if (t < 0) continue;
                    if (!reach[t]) {
                        own_map_free(&ins[t]);
                        own_map_copy(&ins[t], &cur);
                        own_map_free(&initial[t]);
                        own_map_copy(&initial[t], &cur);
                        reach[t] = 1;
                        changed = 1;
                    } else {
                        int ch = 0;
                        int is_loop_region = loop_header[t] || loop_related[t];
                        if (!own_join_maps(fn, &ins[t], &cur,
                                           fn->blocks[t].label,
                                           fn->blocks[bi].label,
                                           is_loop_region, &initial[t],
                                           ctx, &ch)) {
                            own_map_free(&cur);
                            goto fail;
                        }
                        if (ch) changed = 1;
                        if (ctx->msg) {
                            own_map_free(&cur);
                            goto fail;
                        }
                    }
                }
            }
            own_map_free(&cur);
        }
    }
    if (changed && iters >= maxit) {
        own_fail(ctx, "loop-ownership-mismatch",
                 "function '%s': ownership analysis did not converge after %d iterations",
                 fn->name, iters);
        goto fail;
    }
    /* Final strict pass in block order gives deterministic first errors. */
    for (int bi = 0; bi < nb; bi++) {
        if (!reach[bi]) continue;
        OwnMap cur;
        own_map_copy(&cur, &ins[bi]);
        if (own_oom) {
            own_map_free(&cur);
            own_fail(ctx, "verification-oom",
                     "function '%s': allocation failed during ownership analysis", fn->name);
            goto fail;
        }
        int diverged = 0;
        if (!own_block_exec(m, fn, &fn->blocks[bi], bi, &cur, is_entry, ctr,
                            1, ctx, &diverged)) {
            own_map_free(&cur);
            goto fail;
        }
        own_map_free(&cur);
        if (ctx->msg) goto fail;
    }
    for (int i = 0; i < nb; i++) { own_map_free(&ins[i]); own_map_free(&initial[i]); }
    free(reach);
    free(loop_header);
    free(loop_related);
    free(ctx->lastuse);
    ctx->lastuse = NULL;
    free(ctx->origin);
    ctx->origin = NULL;
    free(ins);
    free(initial);
    own_slots_free(&slots);
    return 1;

fail:
    if (own_oom && !ctx->msg)
        own_fail(ctx, "verification-oom",
                 "function '%s': allocation failed during ownership analysis", fn->name);
    for (int i = 0; i < nb; i++) { own_map_free(&ins[i]); own_map_free(&initial[i]); }
    free(ins);
    free(initial);
    free(reach);
    free(loop_header);
    free(loop_related);
    free(ctx->lastuse);
    ctx->lastuse = NULL;
    free(ctx->origin);
    ctx->origin = NULL;
    own_slots_free(&slots);
    return 0;
}

int ir_ownership_verify_with_contracts(const IrModule *m,
                                       const IrOwnershipContract *contracts,
                                       int n_contracts,
                                       char **class_out, char **err_out) {
    if (class_out) *class_out = NULL;
    if (err_out) *err_out = NULL;
    own_oom = 0;
    own_alloc_limit = -2;
    own_alloc_count = 0;
    OwnCtx ctx;
    ctx.cls = NULL;
    ctx.msg = NULL;
    ctx.lastuse = NULL;
    ctx.origin = NULL;
    ctx.max_temp = -1;
    ctx.stride = 1;
    if (!m) {
        own_fail(&ctx, "unknown-ownership", "null IR module");
        goto failed;
    }
    OwnContracts c;
    c.items = contracts;
    c.n = n_contracts;
    for (int fi = 0; fi < m->n_functions; fi++) {
        if (!own_analyze_function(m, &m->functions[fi], &c, &ctx)) {
            if (!ctx.msg) {
                own_fail(&ctx, "unknown-ownership",
                         "function '%s': ownership verification failed",
                         m->functions[fi].name);
            }
            goto failed;
        }
    }
    return 1;
failed:
    if (class_out) *class_out = ctx.cls ? own_strdup(ctx.cls) : NULL;
    if (err_out) {
        *err_out = ctx.msg ? ctx.msg : own_strdup("ownership verification failed");
        ctx.msg = NULL;
    }
    free(ctx.msg);
    return 0;
}

int ir_ownership_verify(const IrModule *m, char **class_out, char **err_out) {
    return ir_ownership_verify_with_contracts(m, NULL, 0, class_out, err_out);
}
