/* bounded.c - SURU 0.15 bounded-memory provenance/escape/slice verifier
 * (C parity pass). Enforces the supported allocation-free vertical slice:
 * scalar Int/Bool code plus non-escaping local fixed-capacity List of Int
 * stored on the stack. Metadata/provenance is compiler-internal; SIR 1
 * remains unchanged. Mirrored by compiler/selfhost/ownership/
 * {storage,regions,lifetimes,escapes}.suru. */
#include "suru/ir.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *cls;
    char *msg;
} BndCtx;

static char *bnd_strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *r = (char *)malloc(n);
    if (r) memcpy(r, s, n);
    return r;
}

static int bnd_fail(BndCtx *ctx, const char *cls, const char *fmt, ...) {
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

static int bnd_global_index(const IrModule *m, const char *slot) {
    if (!m || !slot) return -1;
    for (int i = 0; i < m->n_globals; i++)
        if (m->globals[i].slot && strcmp(m->globals[i].slot, slot) == 0)
            return i;
    return -1;
}

static int bnd_is_scalar_list(SuruType ty) {
    if (!suru_type_is_list(ty)) return 0;
    SuruType elem = suru_type_element(ty);
    return elem == TYPE_INT || elem == TYPE_BOOL;
}

static int bnd_is_bounded_slot_name(const IrFunction *fn, const char *name,
                                    int has_globals) {
    (void)fn;
    (void)has_globals;
    if (!name || !name[0]) return 0;
    const char *dollar = strrchr(name, '$');
    if (!dollar) return 0;
    char *end = NULL;
    long idx = strtol(dollar + 1, &end, 10);
    if (!end || *end != '\0' || idx < 0) return 0;
    return 1;
}

static int bnd_utf8_count(const unsigned char *s, size_t len,
                          long long *cp_out) {
    size_t i = 0;
    long long cp = 0;
    while (i < len) {
        unsigned char c = s[i];
        size_t n;
        unsigned int val;
        if (c < 0x80) { n = 1; i++; cp++; continue; }
        if ((c & 0xE0) == 0xC0) { n = 2; val = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { n = 3; val = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { n = 4; val = c & 0x07; }
        else return 0;
        if (i + n > len) return 0;
        for (size_t k = 1; k < n; k++) {
            if ((s[i + k] & 0xC0) != 0x80) return 0;
            val = (val << 6) | (s[i + k] & 0x3F);
        }
        if ((n == 2 && val < 0x80) || (n == 3 && val < 0x800) ||
            (n == 4 && val < 0x10000)) return 0;
        if (val >= 0xD800 && val <= 0xDFFF) return 0;
        if (val > 0x10FFFF) return 0;
        cp++;
        i += n;
    }
    if (cp_out) *cp_out = cp;
    return 1;
}

typedef struct { const char *name; unsigned char kind; } BndTextSlot;
enum {
    BND_TX_NONE = 0,
    BND_TX_STATIC = 1,
    BND_TX_STACK = 2,
    BND_TX_VIEW = 3,
    BND_TX_ITER = 4
};

static int bnd_name_in(const char **names, int n, const char *name) {
    for (int i = 0; i < n; i++)
        if (strcmp(names[i], name) == 0) return 1;
    return 0;
}

static int bnd_add_name(const char ***names, int *n, const char *name) {
    if (bnd_name_in(*names, *n, name)) return 1;
    const char **nn = (const char **)realloc((void *)*names,
        (size_t)(*n + 1) * sizeof(const char *));
    if (!nn) return 0;
    *names = nn;
    (*names)[(*n)++] = name;
    return 1;
}

typedef struct {
    const IrModule *m;
    const IrFunction *fn;
    SuruType *ttypes;
    int max_temp;
    unsigned char *btemp;
    const char **bslots;
    int n_bslots;
    unsigned char *tkind;
    BndTextSlot *tslots;
    int n_tslots;
    int tslots_cap;
    long long frame_bytes;
    long long stack_limit;
} BndFn;

static unsigned char bnd_text_temp_kind(const BndFn *b, int t) {
    return (t >= 0 && t <= b->max_temp && b->tkind) ? b->tkind[t] : 0;
}
static void bnd_text_temp_set(BndFn *b, int t, unsigned char k) {
    if (t >= 0 && t <= b->max_temp && b->tkind) b->tkind[t] = k;
}
static int bnd_text_slot_find(const BndFn *b, const char *slot) {
    for (int i = 0; i < b->n_tslots; i++)
        if (strcmp(b->tslots[i].name, slot) == 0) return i;
    return -1;
}
static unsigned char bnd_text_slot_kind(const BndFn *b, const char *slot) {
    int i = bnd_text_slot_find(b, slot);
    return i >= 0 ? b->tslots[i].kind : 0;
}
static int bnd_text_slot_set(BndFn *b, const char *slot, unsigned char kind) {
    int i = bnd_text_slot_find(b, slot);
    if (i >= 0) { b->tslots[i].kind = kind; return 1; }
    if (b->n_tslots == b->tslots_cap) {
        int nc = b->tslots_cap ? b->tslots_cap * 2 : 8;
        BndTextSlot *ni = (BndTextSlot *)realloc(b->tslots,
            (size_t)nc * sizeof(BndTextSlot));
        if (!ni) return 0;
        b->tslots = ni;
        b->tslots_cap = nc;
    }
    b->tslots[b->n_tslots].name = slot;
    b->tslots[b->n_tslots].kind = kind;
    b->n_tslots++;
    return 1;
}

static const IrInstr *bnd_find_temp_def(const IrFunction *fn, int temp) {
    if (temp < 0) return NULL;
    for (int bi = 0; bi < fn->n_blocks; bi++) {
        const IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++)
            if (blk->instrs[k].dest == temp && blk->instrs[k].dest >= 0)
                return &blk->instrs[k];
    }
    return NULL;
}

static long long bnd_text_slot_bound(const IrModule *m, const IrFunction *fn,
                                     const char *slot, int depth,
                                     const char *guard);
static long long bnd_text_temp_bound(const IrModule *m, const IrFunction *fn,
                                     int temp, int depth, const char *guard) {
    if (temp < 0 || depth > 32) return -1;
    const IrInstr *def = bnd_find_temp_def(fn, temp);
    if (!def) return -1;
    switch (def->op) {
        case IR_CONST_TEXT:
            return def->a_text ? (long long)strlen(def->a_text) : 0;
        case IR_TEXT_AT:
        case IR_TEXT_CHAR_AT_BYTE:
            return 4;
        case IR_TEXT_JOIN: {
            long long x = bnd_text_temp_bound(m, fn, def->a_temp, depth + 1,
                                              guard);
            long long y = bnd_text_temp_bound(m, fn, def->b_temp, depth + 1,
                                              guard);
            if (x < 0 || y < 0 || x > 1048576 - y) return -1;
            return x + y;
        }
        case IR_TEXT_OF:
            if (suru_type_kind(def->a_type) == SURU_TYPE_TEXT)
                return bnd_text_temp_bound(m, fn, def->a_temp, depth + 1,
                                           guard);
            if (def->a_type == TYPE_BOOL) return 5;
            if (def->a_type == TYPE_INT) return 20;
            return -1;
        case IR_LOAD:
            return bnd_text_slot_bound(m, fn, def->target, depth + 1, guard);
        case IR_GLOBAL_LOAD: {
            for (int fi = 0; fi < m->n_functions; fi++) {
                const IrFunction *f2 = &m->functions[fi];
                for (int bi = 0; bi < f2->n_blocks; bi++) {
                    const IrBlock *blk = &f2->blocks[bi];
                    for (int k = 0; k < blk->n_instrs; k++) {
                        const IrInstr *in = &blk->instrs[k];
                        if (in->op == IR_GLOBAL_INIT && in->target &&
                            def->target &&
                            strcmp(in->target, def->target) == 0) {
                            for (int bi2 = 0; bi2 < f2->n_blocks; bi2++) {
                                const IrBlock *b2 = &f2->blocks[bi2];
                                for (int k2 = 0; k2 < b2->n_instrs; k2++) {
                                    const IrInstr *d2 = &b2->instrs[k2];
                                    if (d2->op == IR_CONST_TEXT &&
                                        d2->dest == in->a_temp)
                                        return d2->a_text ?
                                            (long long)strlen(d2->a_text) : 0;
                                }
                            }
                            return -1;
                        }
                    }
                }
            }
            return -1;
        }
        default:
            return -1;
    }
}

static long long bnd_text_slot_bound(const IrModule *m, const IrFunction *fn,
                                     const char *slot, int depth,
                                     const char *guard) {
    if (!slot || depth > 32) return -1;
    /* Re-entering the slot whose bound is being derived is a capacity cycle
     * (e.g. `set t to join(t, ...)`): the static bound cannot be established,
     * so the slot bound fails closed instead of recursing forever. */
    if (guard && strcmp(slot, guard) == 0) return -1;
    const char *g = guard ? guard : slot;
    long long best = -1;
    for (int bi = 0; bi < fn->n_blocks; bi++) {
        const IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++) {
            const IrInstr *in = &blk->instrs[k];
            if ((in->op == IR_STORE || in->op == IR_GLOBAL_INIT) &&
                in->target && strcmp(in->target, slot) == 0 &&
                (in->a_type == TYPE_TEXT ||
                 suru_type_kind(in->a_type) == SURU_TYPE_TEXT)) {
                long long b = bnd_text_temp_bound(m, fn, in->a_temp,
                                                  depth + 1, g);
                if (b < 0) return -1;
                if (b > best) best = b;
            }
        }
    }
    return best;
}

static int bnd_frame_add(BndFn *b, BndCtx *ctx, const IrFunction *fn,
                         long long bytes, int line) {
    if (bytes < 0 || b->frame_bytes > 1048576LL * 1024LL - bytes)
        return bnd_fail(ctx, "stack-limit-exceeded",
            "function '%s' line %d: bounded frame storage overflow",
            fn->name, line);
    b->frame_bytes += bytes;
    if (b->frame_bytes > b->stack_limit)
        return bnd_fail(ctx, "stack-limit-exceeded",
            "function '%s': bounded frame bytes %lld exceed limit %lld",
            fn->name, b->frame_bytes, b->stack_limit);
    return 1;
}

static int bnd_temp_bounded(const BndFn *b, int t) {
    return t >= 0 && t <= b->max_temp && b->btemp[t];
}

static int bnd_check_no_bounded_operands(BndFn *b, const IrInstr *in,
                                         BndCtx *ctx, int allow_a_list) {
    if (in->a_temp >= 0 && bnd_temp_bounded(b, in->a_temp) && !allow_a_list)
        return bnd_fail(ctx, "storage-escape",
            "function '%s' line %d: bounded list temporary escapes in op %d",
            b->fn->name, in->line, (int)in->op);
    if (in->b_temp >= 0 && bnd_temp_bounded(b, in->b_temp))
        return bnd_fail(ctx, "storage-escape",
            "function '%s' line %d: bounded list temporary escapes in op %d",
            b->fn->name, in->line, (int)in->op);
    for (int i = 0; i < in->n_args; i++) {
        if (bnd_temp_bounded(b, in->arg_temps[i]))
            return bnd_fail(ctx, "storage-escape",
                "function '%s' line %d: bounded list temporary escapes in op %d",
                b->fn->name, in->line, (int)in->op);
    }
    return 1;
}

static int bnd_verify_fn(const IrModule *m, const IrFunction *fn, BndCtx *ctx) {
    BndFn b;
    memset(&b, 0, sizeof(b));
    b.m = m;
    b.fn = fn;
    b.stack_limit = m->bounded_stack_limit > 0 ? m->bounded_stack_limit
                                              : 1048576LL;
    for (int p = 0; p < fn->n_params; p++) {
        if (suru_type_is_reference(fn->params[p].type))
            return bnd_fail(ctx, "bounded-unsupported",
                "function '%s': reference parameter '%s' is not supported in the bounded slice",
                fn->name, fn->params[p].name);
    }
    if (suru_type_is_reference(fn->ret_type))
        return bnd_fail(ctx, "storage-escape",
            "function '%s': returning reference/stack storage is forbidden in the bounded slice",
            fn->name);

    int max_temp = -1;
    for (int bi = 0; bi < fn->n_blocks; bi++) {
        const IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++) {
            const IrInstr *in = &blk->instrs[k];
            if (in->dest > max_temp) max_temp = in->dest;
            if (in->a_temp > max_temp) max_temp = in->a_temp;
            if (in->b_temp > max_temp) max_temp = in->b_temp;
            for (int a = 0; a < in->n_args; a++)
                if (in->arg_temps[a] > max_temp) max_temp = in->arg_temps[a];
        }
    }
    b.max_temp = max_temp;
    if (max_temp >= 0) {
        b.ttypes = (SuruType *)calloc((size_t)max_temp + 1, sizeof(SuruType));
        b.btemp = (unsigned char *)calloc((size_t)max_temp + 1, 1);
        b.tkind = (unsigned char *)calloc((size_t)max_temp + 1, 1);
        if (!b.ttypes || !b.btemp || !b.tkind) {
            free(b.ttypes);
            free(b.btemp);
            free(b.tkind);
            return bnd_fail(ctx, "verification-oom",
                "function '%s': allocation failed in bounded verifier", fn->name);
        }
        for (int bi = 0; bi < fn->n_blocks; bi++) {
            const IrBlock *blk = &fn->blocks[bi];
            for (int k = 0; k < blk->n_instrs; k++) {
                const IrInstr *in = &blk->instrs[k];
                if (in->dest >= 0 && in->dest <= max_temp)
                    b.ttypes[in->dest] = in->dest_type;
            }
        }
    }

    int ok = 1;
    /* First pass: discover local bounded List of Int slots/temps, capacities,
     * and reject unsupported reference types/ops. */
    for (int bi = 0; bi < fn->n_blocks && ok; bi++) {
        const IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs && ok; k++) {
            const IrInstr *in = &blk->instrs[k];
            if (in->op == IR_LIST_MAKE) {
                if (!bnd_is_scalar_list(in->dest_type)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: only fixed-capacity List of Int/Bool is supported",
                        fn->name, in->line);
                    break;
                }
                SuruType elem = suru_type_element(in->dest_type);
                for (int a = 0; a < in->n_args; a++) {
                    int t = in->arg_temps[a];
                    if (t < 0 || t > max_temp || b.ttypes[t] != elem) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded list elements must match Int/Bool element type",
                            fn->name, in->line);
                        break;
                    }
                }
                if (!ok) break;
                int cap = in->n_args > 8 ? in->n_args : 8;
                if (cap > 1048576) {
                    ok = bnd_fail(ctx, "invalid-capacity",
                        "function '%s' line %d: invalid bounded list capacity %d",
                        fn->name, in->line, cap);
                    break;
                }
                long long bytes = ((long long)cap + 2) * 8LL;
                if (b.frame_bytes > 1048576LL * 1024LL - bytes) {
                    ok = bnd_fail(ctx, "stack-limit-exceeded",
                        "function '%s': bounded frame storage overflow", fn->name);
                    break;
                }
                b.frame_bytes += bytes;
                if (b.frame_bytes > b.stack_limit) {
                    ok = bnd_fail(ctx, "stack-limit-exceeded",
                        "function '%s': bounded frame bytes %lld exceed limit %lld",
                        fn->name, b.frame_bytes, b.stack_limit);
                    break;
                }
                if (in->dest >= 0 && in->dest <= max_temp) b.btemp[in->dest] = 1;
            } else if (in->op == IR_STORE && in->a_temp >= 0 &&
                       bnd_temp_bounded(&b, in->a_temp)) {
                if (!bnd_is_bounded_slot_name(fn, in->target, m->n_globals > 0)) {
                    ok = bnd_fail(ctx, "storage-escape",
                        "function '%s' line %d: bounded list escapes local frame via '%s'",
                        fn->name, in->line, in->target ? in->target : "?");
                    break;
                }
                if (bnd_name_in(b.bslots, b.n_bslots, in->target)) {
                    ok = bnd_fail(ctx, "storage-escape",
                        "function '%s' line %d: bounded list assignment/copy is not supported",
                        fn->name, in->line);
                    break;
                }
                if (!bnd_add_name(&b.bslots, &b.n_bslots, in->target)) {
                    ok = bnd_fail(ctx, "verification-oom",
                        "function '%s': allocation failed in bounded verifier", fn->name);
                    break;
                }
            } else if (in->op == IR_LOAD && bnd_is_scalar_list(in->a_type)) {
                if (!bnd_name_in(b.bslots, b.n_bslots, in->target)) {
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: load of bounded List with unknown storage '%s'",
                        fn->name, in->line, in->target ? in->target : "?");
                    break;
                }
                if (in->dest < 0 || in->dest > max_temp || !b.btemp) {
                    ok = bnd_fail(ctx, "verification-oom",
                        "function '%s': invalid bounded list temp", fn->name);
                    break;
                }
                b.btemp[in->dest] = 1;
            } else if (in->op == IR_STORE && in->dest < 0) {
                /* normal store handled in second pass */
            }
        }
    }

    /* Second pass: validate every instruction/type/use/escape. */
    for (int bi = 0; bi < fn->n_blocks && ok; bi++) {
        const IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs && ok; k++) {
            const IrInstr *in = &blk->instrs[k];
            if (in->op == IR_LIST_MAKE) {
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                if (!ok) break;
                continue;
            }
            if (in->op == IR_LIST_LEN) {
                if (in->a_type == TYPE_TEXT ||
                    suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    if (bnd_text_temp_kind(&b, in->a_temp) == BND_TX_NONE) {
                        ok = bnd_fail(ctx, "unknown-storage",
                            "function '%s' line %d: Text length with unknown provenance",
                            fn->name, in->line);
                        break;
                    }
                    continue;
                }
                if (!bnd_is_scalar_list(in->a_type) ||
                    !bnd_temp_bounded(&b, in->a_temp)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded length requires local bounded List of Int/Bool",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 1);
                continue;
            }
            if (in->op == IR_LIST_AT) {
                if (!bnd_is_scalar_list(in->a_type) ||
                    !bnd_temp_bounded(&b, in->a_temp) ||
                    bnd_temp_bounded(&b, in->b_temp) ||
                    in->b_type != TYPE_INT ||
                    in->dest_type != suru_type_element(in->a_type)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded at requires local bounded List of Int/Bool and matching index/result types",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 1);
                continue;
            }
            if (in->op == IR_LIST_APPEND || in->op == IR_LIST_REPLACE ||
                in->op == IR_LIST_REMOVE) {
                if (!bnd_is_scalar_list(in->a_type) ||
                    !bnd_name_in(b.bslots, b.n_bslots, in->target)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: mutation requires local bounded List of Int/Bool",
                        fn->name, in->line);
                    break;
                }
                if (in->op == IR_LIST_APPEND &&
                    (in->a_temp < 0 || in->a_temp > max_temp ||
                     b.ttypes[in->a_temp] != suru_type_element(in->a_type))) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded append element type mismatch",
                        fn->name, in->line);
                    break;
                }
                if (in->op == IR_LIST_REPLACE &&
                    (in->a_temp < 0 || in->a_temp > max_temp ||
                     b.ttypes[in->a_temp] != TYPE_INT ||
                     in->b_temp < 0 || in->b_temp > max_temp ||
                     b.ttypes[in->b_temp] != suru_type_element(in->a_type))) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded replace index/value type mismatch",
                        fn->name, in->line);
                    break;
                }
                if (in->op == IR_LIST_REMOVE &&
                    (in->a_temp < 0 || in->a_temp > max_temp ||
                     b.ttypes[in->a_temp] != TYPE_INT)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded remove index type mismatch",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                if (!ok) break;
                continue;
            }
            if (in->op == IR_COLLECTION_DETACH || in->op == IR_COLLECTION_RELEASE) {
                if (in->a_type == TYPE_TEXT ||
                    suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    int is_entry_fn = strcmp(fn->name, "_suru_entry") == 0;
                    if (bnd_is_bounded_slot_name(fn, in->target, 1) ||
                        (is_entry_fn && bnd_global_index(m, in->target) >= 0))
                        continue;
                }
                if (!bnd_is_scalar_list(in->a_type) ||
                    !bnd_name_in(b.bslots, b.n_bslots, in->target)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded cleanup requires local bounded List of Int/Bool",
                        fn->name, in->line);
                    break;
                }
                continue;
            }
            if (in->op == IR_LOAD) {
                if (in->a_type == TYPE_TEXT ||
                    suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    unsigned char k = bnd_text_slot_kind(&b, in->target);
                    if (k == BND_TX_NONE) {
                        ok = bnd_fail(ctx, "unknown-storage",
                            "function '%s' line %d: load of Text with unknown bounded storage '%s'",
                            fn->name, in->line, in->target ? in->target : "?");
                        break;
                    }
                    bnd_text_temp_set(&b, in->dest, k);
                    continue;
                }
                if (bnd_is_scalar_list(in->a_type)) {
                    /* already validated in first pass; no bounded operand */
                    continue;
                }
                if (suru_type_is_reference(in->a_type)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: reference type not supported in bounded slice",
                        fn->name, in->line);
                    break;
                }
                continue;
            }
            if (in->op == IR_STORE) {
                if (in->a_type == TYPE_TEXT ||
                    suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    unsigned char k = bnd_text_temp_kind(&b, in->a_temp);
                    if (k == BND_TX_NONE) {
                        ok = bnd_fail(ctx, "unknown-storage",
                            "function '%s' line %d: storing Text with unknown provenance",
                            fn->name, in->line);
                        break;
                    }
                    if (!bnd_is_bounded_slot_name(fn, in->target, 1)) {
                        ok = bnd_fail(ctx, "storage-escape",
                            "function '%s' line %d: Text storage escape on store",
                            fn->name, in->line);
                        break;
                    }
                    unsigned char oldk = bnd_text_slot_kind(&b, in->target);
                    if (k == BND_TX_ITER && oldk != BND_TX_NONE &&
                        oldk != BND_TX_ITER) {
                        ok = bnd_fail(ctx, "storage-escape",
                            "function '%s' line %d: iteration Text view escapes its temporary scope",
                            fn->name, in->line);
                        break;
                    }
                    if (!bnd_text_slot_set(&b, in->target, k)) {
                        ok = bnd_fail(ctx, "verification-oom",
                            "function '%s': allocation failed in bounded verifier", fn->name);
                        break;
                    }
                    continue;
                }
                if (bnd_temp_bounded(&b, in->a_temp)) {
                    if (!bnd_is_bounded_slot_name(fn, in->target, m->n_globals > 0)) {
                        ok = bnd_fail(ctx, "storage-escape",
                            "function '%s' line %d: bounded list escape on store",
                            fn->name, in->line);
                        break;
                    }
                    continue;
                }
                if (in->a_type != TYPE_INT && in->a_type != TYPE_BOOL) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: unsupported bounded store type",
                        fn->name, in->line);
                    break;
                }
                continue;
            }
            if (in->op == IR_GLOBAL_LOAD || in->op == IR_GLOBAL_STORE ||
                in->op == IR_GLOBAL_INIT) {
                int gi = bnd_global_index(m, in->target);
                if (gi < 0) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: global '%s' not declared as bounded scalar",
                        fn->name, in->line, in->target ? in->target : "?");
                    break;
                }
                SuruType gty = m->globals[gi].type;
                if (gty != TYPE_INT && gty != TYPE_BOOL && gty != TYPE_TEXT) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: only Int/Bool/immutable literal Text bounded globals are supported",
                        fn->name, in->line);
                    break;
                }
                if (gty == TYPE_TEXT && m->globals[gi].mutable_) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: mutable Text globals are not supported in bounded mode",
                        fn->name, in->line);
                    break;
                }
                if (in->op == IR_GLOBAL_INIT) {
                    if (gty == TYPE_TEXT) {
                        const IrInstr *idef = bnd_find_temp_def(fn, in->a_temp);
                        if (!idef || idef->op != IR_CONST_TEXT) {
                            ok = bnd_fail(ctx, "storage-escape",
                                "function '%s' line %d: immutable Text global must be initialized from a static literal",
                                fn->name, in->line);
                            break;
                        }
                    }
                    if (in->a_type != gty ||
                        !bnd_check_no_bounded_operands(&b, in, ctx, 0)) {
                        ok = bnd_fail(ctx, "invalid-global-init",
                            "function '%s' line %d: bounded global initializer type mismatch",
                            fn->name, in->line);
                        break;
                    }
                } else if (in->op == IR_GLOBAL_LOAD) {
                    if (in->dest_type != gty ||
                        !bnd_check_no_bounded_operands(&b, in, ctx, 0)) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded global load type mismatch",
                            fn->name, in->line);
                        break;
                    }
                    if (gty == TYPE_TEXT)
                        bnd_text_temp_set(&b, in->dest, BND_TX_STATIC);
                } else {
                    if (!m->globals[gi].mutable_) {
                        ok = bnd_fail(ctx, "invalid-global-store",
                            "function '%s' line %d: store to immutable bounded global '%s'",
                            fn->name, in->line, m->globals[gi].name ? m->globals[gi].name : "?");
                        break;
                    }
                    if (in->a_type != gty ||
                        !bnd_check_no_bounded_operands(&b, in, ctx, 0)) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded global store type mismatch",
                            fn->name, in->line);
                        break;
                    }
                }
                continue;
            }
            if (in->op == IR_CONST_TEXT) {
                const char *imm = in->a_text ? in->a_text : "";
                long long cp = 0;
                if (!bnd_utf8_count((const unsigned char *)imm, strlen(imm), &cp)) {
                    ok = bnd_fail(ctx, "invalid-utf8-literal",
                        "function '%s' line %d: bounded Text literal is not valid UTF-8",
                        fn->name, in->line);
                    break;
                }
                bnd_text_temp_set(&b, in->dest, BND_TX_STATIC);
                continue;
            }
            if (in->op == IR_TEXT_AT) {
                unsigned char k = bnd_text_temp_kind(&b, in->a_temp);
                if (k == BND_TX_NONE || in->dest_type != TYPE_TEXT) {
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: bounded Text at requires Text source",
                        fn->name, in->line);
                    break;
                }
                if (!bnd_frame_add(&b, ctx, fn, 40, in->line)) { ok = 0; break; }
                bnd_text_temp_set(&b, in->dest, BND_TX_VIEW);
                continue;
            }
            if (in->op == IR_TEXT_BYTE_LEN) {
                if (bnd_text_temp_kind(&b, in->a_temp) == BND_TX_NONE) {
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: Text byte length requires Text source",
                        fn->name, in->line);
                    break;
                }
                continue;
            }
            if (in->op == IR_TEXT_CHAR_AT_BYTE) {
                if (bnd_text_temp_kind(&b, in->a_temp) == BND_TX_NONE) {
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: Text iteration requires Text source",
                        fn->name, in->line);
                    break;
                }
                if (!bnd_frame_add(&b, ctx, fn, 40, in->line)) { ok = 0; break; }
                bnd_text_temp_set(&b, in->dest, BND_TX_ITER);
                continue;
            }
            if (in->op == IR_TEXT_ADVANCE) {
                if (bnd_text_temp_kind(&b, in->a_temp) == BND_TX_NONE) {
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: Text advance requires Text source",
                        fn->name, in->line);
                    break;
                }
                continue;
            }
            if (in->op == IR_TEXT_JOIN) {
                long long ba = bnd_text_temp_bound(m, fn, in->a_temp, 0, NULL);
                long long bb = bnd_text_temp_bound(m, fn, in->b_temp, 0, NULL);
                if (ba < 0 || bb < 0 || ba > 1048576 - bb) {
                    ok = bnd_fail(ctx, ba < 0 || bb < 0 ? "text-capacity-unknown"
                                                        : "text-capacity-overflow",
                        "function '%s' line %d: bounded Text join capacity cannot be established",
                        fn->name, in->line);
                    break;
                }
                long long cap = ba + bb;
                if (!bnd_frame_add(&b, ctx, fn, cap + 40, in->line)) { ok = 0; break; }
                bnd_text_temp_set(&b, in->dest, BND_TX_STACK);
                continue;
            }
            if (in->op == IR_TEXT_OF) {
                if (suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    unsigned char k = bnd_text_temp_kind(&b, in->a_temp);
                    if (k == BND_TX_NONE) {
                        ok = bnd_fail(ctx, "unknown-storage",
                            "function '%s' line %d: Text conversion requires bounded Text source",
                            fn->name, in->line);
                        break;
                    }
                    bnd_text_temp_set(&b, in->dest, k);
                    continue;
                }
                if (in->a_type != TYPE_INT && in->a_type != TYPE_BOOL) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded text_of supports Int/Bool/Text only",
                        fn->name, in->line);
                    break;
                }
                long long cap = (in->a_type == TYPE_BOOL) ? 5 : 20;
                if (!bnd_frame_add(&b, ctx, fn, cap + 40, in->line)) { ok = 0; break; }
                bnd_text_temp_set(&b, in->dest, BND_TX_STACK);
                continue;
            }
            if (in->op == IR_SHOW) {
                if (in->a_type == TYPE_TEXT ||
                    suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    if (bnd_text_temp_kind(&b, in->a_temp) == BND_TX_NONE) {
                        ok = bnd_fail(ctx, "unknown-storage",
                            "function '%s' line %d: show Text with unknown provenance",
                            fn->name, in->line);
                        break;
                    }
                    continue;
                }
                if (in->a_type != TYPE_INT && in->a_type != TYPE_BOOL) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded show supports Int/Bool/Text only",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                continue;
            }
            if (in->op == IR_CALL) {
                SuruType rt = TYPE_NONE;
                int found = 0;
                for (int fi = 0; fi < m->n_functions; fi++) {
                    if (strcmp(m->functions[fi].name, in->target) == 0) {
                        rt = m->functions[fi].ret_type;
                        for (int p = 0; p < m->functions[fi].n_params; p++)
                            if (suru_type_is_reference(m->functions[fi].params[p].type)) {
                                ok = bnd_fail(ctx, "bounded-unsupported",
                                    "function '%s' line %d: bounded calls require scalar signatures",
                                    fn->name, in->line);
                            }
                        if (!ok) break;
                        found = 1;
                        break;
                    }
                }
                if (!ok) break;
                if (!found || suru_type_is_reference(rt)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded call requires existing scalar function",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                if (!ok) break;
                for (int a = 0; a < in->n_args; a++) {
                    if (in->arg_temps[a] >= 0 && in->arg_temps[a] <= max_temp &&
                        suru_type_is_reference(b.ttypes[in->arg_temps[a]])) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded call arguments must be scalar",
                            fn->name, in->line);
                        break;
                    }
                }
                continue;
            }
            if (in->op == IR_BINOP) {
                if (in->a_type == TYPE_TEXT ||
                    suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    if (in->binop != OP_IS && in->binop != OP_DIFFERS_FROM) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: unsupported bounded Text binop",
                            fn->name, in->line);
                        break;
                    }
                    if ((in->a_temp >= 0 &&
                         bnd_text_temp_kind(&b, in->a_temp) == BND_TX_NONE) ||
                        bnd_text_temp_kind(&b, in->b_temp) == BND_TX_NONE) {
                        ok = bnd_fail(ctx, "unknown-storage",
                            "function '%s' line %d: Text equality with unknown provenance",
                            fn->name, in->line);
                        break;
                    }
                    continue;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                continue;
            }
            if (in->op == IR_RET) {
                if (suru_type_is_reference(fn->ret_type) ||
                    (in->a_temp >= 0 &&
                     bnd_text_temp_kind(&b, in->a_temp) != BND_TX_NONE) ||
                    in->a_type == TYPE_TEXT ||
                    suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    ok = bnd_fail(ctx, "storage-escape",
                        "function '%s' line %d: returning Text/reference storage is forbidden",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                continue;
            }
            if (in->op == IR_CONST_I64 || in->op == IR_CONST_BOOL ||
                in->op == IR_UNOP ||
                in->op == IR_BR || in->op == IR_BR_COND ||
                in->op == IR_UNREACHABLE) {
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                continue;
            }
            if (in->op == IR_FAIL_WITH) {
                ok = bnd_fail(ctx, "bounded-unsupported",
                    "function '%s' line %d: fail_with is not supported in the bounded slice",
                    fn->name, in->line);
                break;
            }
            ok = bnd_fail(ctx, "bounded-unsupported",
                "function '%s' line %d: operation %d is not supported in the bounded slice",
                fn->name, in->line, (int)in->op);
        }
    }

    free(b.ttypes);
    free(b.btemp);
    free(b.tkind);
    free(b.tslots);
    free((void *)b.bslots);
    return ok;
}

int ir_bounded_verify(const IrModule *m, char **class_out, char **err_out) {
    if (class_out) *class_out = NULL;
    if (err_out) *err_out = NULL;
    if (!m) return 0;
    BndCtx ctx;
    ctx.cls = NULL;
    ctx.msg = NULL;
    /* Validate static scalar globals and deterministic declaration-order
     * initialization in the entry block before any call. */
    if (m->n_globals > 0) {
        unsigned char *inited = (unsigned char *)calloc((size_t)m->n_globals, 1);
        if (!inited) {
            bnd_fail(&ctx, "verification-oom",
                "bounded verifier allocation failed for global state");
            goto failed;
        }
        for (int gi = 0; gi < m->n_globals; gi++) {
            SuruType gty = m->globals[gi].type;
            if (gty != TYPE_INT && gty != TYPE_BOOL && gty != TYPE_TEXT) {
                free(inited);
                bnd_fail(&ctx, "bounded-unsupported",
                    "global '%s': only Int/Bool/immutable literal Text bounded globals are supported",
                    m->globals[gi].name ? m->globals[gi].name : "?");
                goto failed;
            }
            if (gty == TYPE_TEXT && m->globals[gi].mutable_) {
                free(inited);
                bnd_fail(&ctx, "bounded-unsupported",
                    "global '%s': mutable bounded Text globals are not supported",
                    m->globals[gi].name ? m->globals[gi].name : "?");
                goto failed;
            }
        }
        int last_idx = -1;
        int seen_call = 0;
        int saw_entry = 0;
        for (int fi = 0; fi < m->n_functions; fi++) {
            const IrFunction *fn = &m->functions[fi];
            int is_entry_fn = strcmp(fn->name, "_suru_entry") == 0;
            for (int bi = 0; bi < fn->n_blocks; bi++) {
                const IrBlock *blk = &fn->blocks[bi];
                int is_entry_block = is_entry_fn && blk->label &&
                                     strcmp(blk->label, "entry") == 0;
                if (is_entry_block) saw_entry = 1;
                for (int k = 0; k < blk->n_instrs; k++) {
                    const IrInstr *in = &blk->instrs[k];
                    if (in->op == IR_GLOBAL_INIT) {
                        if (!is_entry_block) {
                            free(inited);
                            bnd_fail(&ctx, "invalid-global-init",
                                "function '%s': bounded global initialization must be in _suru_entry entry block",
                                fn->name);
                            goto failed;
                        }
                        int gi = bnd_global_index(m, in->target);
                        if (gi < 0 || inited[gi]) {
                            free(inited);
                            bnd_fail(&ctx, "invalid-global-init",
                                "function '%s' line %d: invalid or duplicate bounded global initialization",
                                fn->name, in->line);
                            goto failed;
                        }
                        if (seen_call || gi <= last_idx) {
                            free(inited);
                            bnd_fail(&ctx, "storage-order-violation",
                                "function '%s' line %d: bounded global initialization must be deterministic declaration order before calls",
                                fn->name, in->line);
                            goto failed;
                        }
                        inited[gi] = 1;
                        last_idx = gi;
                    } else if (is_entry_block && in->op == IR_CALL) {
                        seen_call = 1;
                    } else if (is_entry_block &&
                               (in->op == IR_GLOBAL_LOAD || in->op == IR_GLOBAL_STORE)) {
                        int gi = bnd_global_index(m, in->target);
                        if (gi >= 0 && !inited[gi]) {
                            free(inited);
                            bnd_fail(&ctx, "use-of-uninitialized",
                                "function '%s' line %d: bounded global access before initialization",
                                fn->name, in->line);
                            goto failed;
                        }
                    }
                }
            }
        }
        for (int gi = 0; gi < m->n_globals; gi++) {
            if (!inited[gi]) {
                free(inited);
                bnd_fail(&ctx, "invalid-global-init",
                    "global '%s': bounded global has no deterministic initialization",
                    m->globals[gi].name ? m->globals[gi].name : "?");
                goto failed;
            }
        }
        free(inited);
        (void)saw_entry;
    }
    for (int fi = 0; fi < m->n_functions; fi++) {
        if (!bnd_verify_fn(m, &m->functions[fi], &ctx)) goto failed;
    }
    return 1;
failed:
    if (class_out) *class_out = ctx.cls ? bnd_strdup(ctx.cls) : NULL;
    if (err_out) {
        *err_out = ctx.msg ? ctx.msg : bnd_strdup("bounded verification failed");
        ctx.msg = NULL;
    }
    free(ctx.msg);
    return 0;
}
