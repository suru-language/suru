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

/* Fail-closed verifier allocation wrappers with deterministic failure
 * injection for tests (SURU_VERIFY_FAIL_ALLOC_AFTER=N). Any allocation
 * failure is treated as verification-oom (never accepted code). */
static int bnd_oom = 0;
static long long bnd_alloc_limit = -2;
static long long bnd_alloc_count = 0;

static void *bnd_sys_malloc(size_t n) { return malloc(n); }
static void *bnd_sys_calloc(size_t n, size_t s) { return calloc(n, s); }
static void *bnd_sys_realloc(void *p, size_t n) { return realloc(p, n); }

static int bnd_should_fail_alloc(void) {
    if (bnd_alloc_limit == -2) {
        const char *e = getenv("SURU_VERIFY_FAIL_ALLOC_AFTER");
        bnd_alloc_limit = (e && e[0]) ? atoll(e) : -1;
    }
    long long cur = bnd_alloc_count++;
    if (bnd_alloc_limit >= 0 && cur >= bnd_alloc_limit) {
        bnd_oom = 1;
        return 1;
    }
    return 0;
}

static void *bnd_xmalloc(size_t n) {
    if (bnd_should_fail_alloc()) return NULL;
    return bnd_sys_malloc(n);
}
static void *bnd_xcalloc(size_t n, size_t s) {
    if (bnd_should_fail_alloc()) return NULL;
    return bnd_sys_calloc(n, s);
}
static void *bnd_xrealloc(void *p, size_t n) {
    if (bnd_should_fail_alloc()) return NULL;
    return bnd_sys_realloc(p, n);
}

#define malloc bnd_xmalloc
#define calloc bnd_xcalloc
#define realloc bnd_xrealloc

typedef struct {
    const char *cls;
    char *msg;
    const char *cur_fn;
    int cur_line;
    const char *cur_op;
    char cur_var[64];
    char *detail;
} BndCtx;

static char *bnd_strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *r = (char *)malloc(n);
    if (r) memcpy(r, s, n);
    return r;
}

static const char *bnd_op_name(IrOp op) {
    switch (op) {
        case IR_CONST_I64: return "const.i64";
        case IR_CONST_TEXT: return "const.text";
        case IR_CONST_BOOL: return "const.bool";
        case IR_LOAD: return "load";
        case IR_STORE: return "store";
        case IR_BINOP: return "binop";
        case IR_UNOP: return "unop";
        case IR_CALL: return "call";
        case IR_SHOW: return "show";
        case IR_BR_COND: return "br_cond";
        case IR_BR: return "br";
        case IR_RET: return "ret";
        case IR_UNREACHABLE: return "unreachable";
        case IR_LIST_MAKE: return "list.make";
        case IR_LIST_AT: return "list.at";
        case IR_LIST_LEN: return "collection.len";
        case IR_MAP_MAKE: return "map.make";
        case IR_MAP_GET: return "map.get";
        case IR_MAP_CONTAINS: return "map.contains";
        case IR_LIST_APPEND: return "list.append";
        case IR_LIST_REPLACE: return "list.replace";
        case IR_LIST_REMOVE: return "list.remove";
        case IR_MAP_INSERT: return "map.insert";
        case IR_MAP_REPLACE: return "map.replace";
        case IR_MAP_REMOVE: return "map.remove";
        case IR_SET_MAKE: return "set.make";
        case IR_SET_ADD: return "set.add";
        case IR_SET_DISCARD: return "set.discard";
        case IR_SET_CONTAINS: return "set.contains";
        case IR_SET_AT: return "set.at";
        case IR_SET_UNION: return "set.union";
        case IR_SET_INTERSECTION: return "set.intersection";
        case IR_SET_DIFFERENCE: return "set.difference";
        case IR_TEXT_AT: return "text.at";
        case IR_TEXT_GATHER: return "text.gather";
        case IR_TEXT_READ: return "text.read";
        case IR_SET_SORTED: return "set.sorted";
        case IR_MAP_SORTED_KEYS: return "map.sorted_keys";
        case IR_MAP_KEY_AT: return "map.key_at";
        case IR_TEXT_JOIN: return "text.join";
        case IR_TEXT_OF: return "text.of";
        case IR_TEXT_BYTE_LEN: return "text.byte_len";
        case IR_TEXT_CHAR_AT_BYTE: return "text.char_at_byte";
        case IR_TEXT_ADVANCE: return "text.advance";
        case IR_ARGS_COUNT: return "args.count";
        case IR_ARG: return "args.arg";
        case IR_FAIL_WITH: return "fail_with";
        case IR_FILE_EXISTS: return "file.exists";
        case IR_TEXT_CHAR_CODE: return "text.char_code";
        case IR_GLOBAL_LOAD: return "global.load";
        case IR_GLOBAL_INIT: return "global.init";
        case IR_GLOBAL_STORE: return "global.store";
        case IR_COLLECTION_DETACH: return "collection.detach";
        case IR_COLLECTION_RELEASE: return "collection.release";
    }
    return "unknown";
}

static void bnd_sanitize(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    size_t j = 0;
    if (src) {
        for (size_t i = 0; src[i] && j + 1 < cap; i++) {
            unsigned char ch = (unsigned char)src[i];
            dst[j++] = (ch < 0x20 || ch == 0x7f) ? '?' : (char)ch;
        }
    }
    dst[j] = '\0';
}

static void bnd_ctx_site(BndCtx *ctx, const IrFunction *fn, const IrInstr *in) {
    if (!ctx) return;
    ctx->cur_fn = fn ? fn->name : NULL;
    ctx->cur_line = in ? in->line : 0;
    ctx->cur_op = in ? bnd_op_name(in->op) : NULL;
    ctx->cur_var[0] = '\0';
    if (in) {
        if (in->op == IR_CALL && in->target && in->target[0]) {
            bnd_sanitize(ctx->cur_var, sizeof(ctx->cur_var), in->target);
        } else if (in->target && in->target[0]) {
            bnd_sanitize(ctx->cur_var, sizeof(ctx->cur_var), in->target);
        } else if (in->dest >= 0) {
            snprintf(ctx->cur_var, sizeof(ctx->cur_var), "%%t%d", in->dest);
        } else if (in->a_var && in->a_var[0]) {
            bnd_sanitize(ctx->cur_var, sizeof(ctx->cur_var), in->a_var);
        }
    }
}

static void bnd_ctx_detail(BndCtx *ctx) {
    if (!ctx || ctx->detail) return;
    char fn[128], op[64], var[64], linebuf[32];
    bnd_sanitize(fn, sizeof(fn), ctx->cur_fn);
    bnd_sanitize(op, sizeof(op), ctx->cur_op);
    bnd_sanitize(var, sizeof(var), ctx->cur_var);
    if (fn[0] == '\0') snprintf(fn, sizeof(fn), "-");
    if (op[0] == '\0') snprintf(op, sizeof(op), "-");
    if (var[0] == '\0') snprintf(var, sizeof(var), "-");
    if (ctx->cur_line > 0) snprintf(linebuf, sizeof(linebuf), "%d", ctx->cur_line);
    else snprintf(linebuf, sizeof(linebuf), "-");
    const char *cls = (ctx->cls && ctx->cls[0]) ? ctx->cls : "-";
    char clsbuf[64];
    bnd_sanitize(clsbuf, sizeof(clsbuf), cls);
    int n = snprintf(NULL, 0,
        "class=%s function=%s line=%s op=%s variable=%s",
        clsbuf, fn, linebuf, op, var);
    if (n < 0) return;
    ctx->detail = (char *)malloc((size_t)n + 1);
    if (ctx->detail)
        snprintf(ctx->detail, (size_t)n + 1,
            "class=%s function=%s line=%s op=%s variable=%s",
            clsbuf, fn, linebuf, op, var);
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
        bnd_ctx_detail(ctx);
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

static int bnd_is_text_elem(SuruType t) {
    return t == TYPE_TEXT || suru_type_kind(t) == SURU_TYPE_TEXT;
}

static int bnd_is_text_list(SuruType ty) {
    if (!suru_type_is_list(ty)) return 0;
    return bnd_is_text_elem(suru_type_element(ty));
}

/* 0.20 bounded primitive Map/Set supported shapes. Maps always have Int keys
 * and Int/Bool values; Sets have Int/Bool elements. */
static int bnd_is_scalar_map(SuruType ty) {
    if (!suru_type_is_map(ty)) return 0;
    SuruType kt = suru_type_key(ty);
    SuruType vt = suru_type_value(ty);
    return kt == TYPE_INT && (vt == TYPE_INT || vt == TYPE_BOOL);
}

static int bnd_is_scalar_set(SuruType ty) {
    if (!suru_type_is_set(ty)) return 0;
    SuruType et = suru_type_element(ty);
    return et == TYPE_INT || et == TYPE_BOOL;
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

/* ---- 0.18 bounded Text provenance/lifetime model --------------------- */
/* Origins of the backing bytes (what the descriptor points at). */
/* Origins bit layout: bit0 static literal, bit1 callee-local stack,
 * bit(2+i) backing bytes of Text parameter i. */
#define BND_O_STATIC 0
#define BND_O_LOCAL 1
#define BND_O_PARAM_BASE 2
#define BND_ORIG_MAX_PARAMS 60
#define BND_ORIG_UNKNOWN (1ULL << 63)
#define BND_LIST_ORIGIN_EXACT_MAX 64

static int bnd_has_param_origin(unsigned long long o) {
    unsigned long long mask = ~((1ULL << BND_O_STATIC) |
                                (1ULL << BND_O_LOCAL) |
                                BND_ORIG_UNKNOWN);
    return (o & mask) != 0;
}
/* Scope tag: iteration views may not escape their loop scope. */
enum { BND_SCOPE_ORD = 0, BND_SCOPE_ITER = 1 };
/* Descriptor storage location (documentation; all known are readable). */
enum {
    BND_DESC_NONE = 0,
    BND_DESC_STATIC = 1,
    BND_DESC_FRAME = 2,
    BND_DESC_CALLER = 3
};

typedef struct {
    unsigned long long origins; /* bit0 static, bit1 local, bit(2+i) param i */
    unsigned char desc;
    unsigned char scope;
    unsigned char reused; /* loop-reused local construction buffer */
} BndTState;

/* Feature B: explicit collection provenance/origin state.
 * A bounded Map/Set value is described by a state plus the set of
 * creation-site identities (path-exclusive alternatives) that may be live:
 *   state 0 absent   - no value on any incoming path
 *   state 1 present  - value on every path; n_alt/ids hold the alternatives
 *   state 2 maybe    - value on some paths only (keep alternatives for
 *                      recovery; loads still reject with the existing class)
 *   state 3 unknown  - provenance cannot be represented safely; storage-
 *                      sensitive ops reject with the existing class
 * The alternative set is capped at BND_ALT_MAX; exceeding degrades to
 * unknown, never to a guessed single identity.
 * Bounded List of Text value state: list identity = IR_LIST_MAKE dest temp. */
#define BND_ALT_MAX 8
typedef struct {
    int ids[BND_ALT_MAX];
    int n_alt; /* number of alternatives; 0 when absent */
    unsigned char state; /* 0 absent, 1 present, 2 maybe, 3 unknown */
} BndVal;

/* Bounded List of Text value state: list identity = IR_LIST_MAKE dest temp. */
typedef BndVal BndLVal;

/* Bounded Map/Set value state: identity = make/algebra dest temp. */
typedef BndVal BndCVal;

static void bnd_val_clear(BndVal *v) {
    v->state = 0;
    v->n_alt = 0;
}

static void bnd_val_set_single(BndVal *v, int id) {
    v->state = 1;
    v->n_alt = 1;
    v->ids[0] = id;
}

#define bnd_lval_clear(v) bnd_val_clear(v)
#define bnd_lval_set_single(v, id) bnd_val_set_single(v, id)
#define bnd_cval_clear(v) bnd_val_clear(v)
#define bnd_cval_set_single(v, id) bnd_val_set_single(v, id)

static int bnd_alt_contains(const int *ids, int n, int id) {
    for (int i = 0; i < n; i++)
        if (ids[i] == id) return 1;
    return 0;
}

static int bnd_alt_sets_equal(const int *a, int na, const int *b, int nb) {
    if (na != nb) return 0;
    for (int i = 0; i < na; i++)
        if (!bnd_alt_contains(b, nb, a[i])) return 0;
    return 1;
}


/* Union two identity sets. On success stores the union into dst and returns
 * 1; if the union would exceed BND_ALT_MAX returns 0 (caller degrades to
 * unknown). Duplicate ids are dropped. */
static int bnd_alt_union(int *dst_ids, int *dst_n, const int *a, int na,
                         const int *b, int nb) {
    int tmp[BND_ALT_MAX];
    int n = 0;
    if (na < 0 || na > BND_ALT_MAX || nb < 0 || nb > BND_ALT_MAX) return 0;
    for (int i = 0; i < na; i++) {
        if (bnd_alt_contains(tmp, n, a[i])) continue;
        if (n >= BND_ALT_MAX) return 0;
        tmp[n++] = a[i];
    }
    for (int i = 0; i < nb; i++) {
        if (bnd_alt_contains(tmp, n, b[i])) continue;
        if (n >= BND_ALT_MAX) return 0;
        tmp[n++] = b[i];
    }
    for (int i = 0; i < n; i++) dst_ids[i] = tmp[i];
    *dst_n = n;
    return 1;
}

/* Reads/equality run only when every path carries a known identity. */
static int bnd_val_present(const BndVal *v) {
    return v && v->state == 1 && v->n_alt > 0 && v->n_alt <= BND_ALT_MAX;
}

static int bnd_val_present_in_range(const BndVal *v, int max_temp) {
    if (!bnd_val_present(v)) return 0;
    for (int i = 0; i < v->n_alt; i++)
        if (v->ids[i] < 0 || v->ids[i] > max_temp) return 0;
    return 1;
}

/* Merge two collection/list provenance values at a join. This is the
 * explicit state lattice:
 *   absent  + absent  -> absent
 *   unknown + any     -> unknown
 *   absent  + present -> maybe retaining the alternatives
 *   present + present -> present with the union of alternatives
 *   maybe   + known   -> maybe with the union of alternatives
 * Exceeding BND_ALT_MAX degrades to unknown, never to a guessed identity.
 * The join never hard-fails; a changed result marks `changed` (monotone
 * fixed-point termination). */
static int bnd_alt_merge(const IrFunction *fn, BndVal *d, const BndVal *s,
                         int hard_mismatch, const char *what,
                         const char *target_label, BndCtx *ctx,
                         int *changed) {
    (void)fn; (void)hard_mismatch; (void)what; (void)target_label;
    (void)ctx;
    BndVal res;
    bnd_val_clear(&res);
    int ds = d->state, ss = s->state;
    int dknown = (ds == 1 || ds == 2);
    int sknown = (ss == 1 || ss == 2);
    if (ds > 3 || ss > 3 ||
        (dknown && (d->n_alt <= 0 || d->n_alt > BND_ALT_MAX)) ||
        (sknown && (s->n_alt <= 0 || s->n_alt > BND_ALT_MAX))) {
        res.state = 3;
    } else if (ds == 3 || ss == 3) {
        res.state = 3;
    } else if (ds == 0 && ss == 0) {
        res.state = 0;
    } else {
        int new_ids[BND_ALT_MAX];
        int new_n = 0;
        if (!bnd_alt_union(new_ids, &new_n,
                           dknown ? d->ids : NULL, dknown ? d->n_alt : 0,
                           sknown ? s->ids : NULL, sknown ? s->n_alt : 0) ||
            new_n <= 0) {
            res.state = 3;
        } else {
            if (ds == 1 && ss == 1)
                res.state = 1;
            else
                res.state = 2;
            res.n_alt = new_n;
            memcpy(res.ids, new_ids, (size_t)new_n * sizeof(int));
        }
    }
    int same = (d->state == res.state);
    if (same) {
        if (res.state == 1 || res.state == 2)
            same = (d->n_alt == res.n_alt &&
                    bnd_alt_sets_equal(d->ids, d->n_alt,
                                       res.ids, res.n_alt));
        else
            same = (d->n_alt == 0);
    }
    if (same) return 1;
    *d = res;
    *changed = 1;
    return 1;
}

typedef struct { const char *name; } BndSlotEnt;

/* Per-function summary of a Text return (symbolic origins only). */
enum { BND_SUM_UNKNOWN = 0, BND_SUM_VERIFIED = 1, BND_SUM_FAILED = 2 };
typedef struct {
    unsigned long long origins; /* symbolic: bit0 static, bit(2+i) param i */
    unsigned char state;
} BndSummary;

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
    unsigned char *bnew; /* temp is a fresh IR_LIST_MAKE result */
    const char **bslots;
    int n_bslots;
    long long frame_bytes;
    long long stack_limit;
} BndFn;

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

/* Exact per-index List of Text origin helpers (plan B).  A list identity
 * tracks a statically known length and one origin bitmask per element while
 * length <= BND_LIST_ORIGIN_EXACT_MAX; otherwise exact state is dropped and
 * callers fall back to the whole-list union `lorig`. */
static int bnd_list_const_index(const IrFunction *fn, int temp, long long *idx) {
    if (!fn || temp < 0) return 0;
    const IrInstr *d = bnd_find_temp_def(fn, temp);
    if (!d || d->op != IR_CONST_I64) return 0;
    if (d->a_int < 0 || d->a_int >= BND_LIST_ORIGIN_EXACT_MAX) return 0;
    *idx = d->a_int;
    return 1;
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

/* 0.20 static capacity inference for bounded Map/Set identities.
 * Returns >=0 on success, -1 when unknown, -2 when overflow/invalid. */
static long long bnd_coll_slot_cap(const IrFunction *fn, const char *slot,
                                   int depth, const char *guard);
static long long bnd_coll_temp_cap(const IrFunction *fn, int temp, int depth,
                                   const char *guard) {
    if (temp < 0 || depth > 32) return -1;
    const IrInstr *def = bnd_find_temp_def(fn, temp);
    if (!def) return -1;
    switch (def->op) {
        case IR_MAP_MAKE: {
            int entries = def->n_args / 2;
            return entries > 8 ? entries : 8;
        }
        case IR_SET_MAKE:
            return def->n_args > 8 ? def->n_args : 8;
        case IR_SET_UNION: {
            long long a = bnd_coll_temp_cap(fn, def->a_temp, depth + 1, guard);
            long long b = bnd_coll_temp_cap(fn, def->b_temp, depth + 1, guard);
            if (a == -2 || b == -2) return -2;
            if (a < 0 || b < 0) return -1;
            if (a > 1048576 - b) return -2;
            return a + b;
        }
        case IR_SET_INTERSECTION: {
            long long a = bnd_coll_temp_cap(fn, def->a_temp, depth + 1, guard);
            long long b = bnd_coll_temp_cap(fn, def->b_temp, depth + 1, guard);
            if (a == -2 || b == -2) return -2;
            if (a < 0 || b < 0) return -1;
            return a < b ? a : b;
        }
        case IR_SET_DIFFERENCE:
        case IR_SET_SORTED:
        case IR_MAP_SORTED_KEYS:
            return bnd_coll_temp_cap(fn, def->a_temp, depth + 1, guard);
        case IR_LOAD:
            return bnd_coll_slot_cap(fn, def->target, depth + 1, guard);
        default:
            return -1;
    }
}

static long long bnd_coll_slot_cap(const IrFunction *fn, const char *slot,
                                   int depth, const char *guard) {
    if (!slot || depth > 32) return -1;
    if (guard && strcmp(slot, guard) == 0) return -1;
    const char *g = guard ? guard : slot;
    long long best = -1;
    for (int bi = 0; bi < fn->n_blocks; bi++) {
        const IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++) {
            const IrInstr *in = &blk->instrs[k];
            if (in->op != IR_STORE || !in->target ||
                strcmp(in->target, slot) != 0)
                continue;
            if (!bnd_is_scalar_map(in->a_type) &&
                !bnd_is_scalar_set(in->a_type))
                continue;
            long long c = bnd_coll_temp_cap(fn, in->a_temp, depth + 1, g);
            if (c < 0) return c;
            if (best < 0) best = c;
            else if (best != c) return -1;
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


/* ---- 0.18 CFG provenance/lifetime pass ----------------------------- */

static int bnd_is_text_type(SuruType t) {
    return t == TYPE_TEXT || suru_type_kind(t) == SURU_TYPE_TEXT;
}

static int bnd_fn_index(const IrModule *m, const char *name) {
    if (!m || !name) return -1;
    for (int i = 0; i < m->n_functions; i++)
        if (strcmp(m->functions[i].name, name) == 0) return i;
    return -1;
}

static int bnd_block_index(const IrFunction *fn, const char *label) {
    if (!fn || !label) return -1;
    for (int i = 0; i < fn->n_blocks; i++)
        if (fn->blocks[i].label && strcmp(fn->blocks[i].label, label) == 0)
            return i;
    return -1;
}

typedef struct { const char **names; int n; int cap; } BndSlotNames;

static int bnd_slot_names_add(BndSlotNames *sn, const char *name) {
    if (!sn || !name || !name[0]) return 1;
    for (int i = 0; i < sn->n; i++)
        if (strcmp(sn->names[i], name) == 0) return 1;
    if (sn->n == sn->cap) {
        int nc = sn->cap ? sn->cap * 2 : 8;
        const char **nn = (const char **)realloc((void *)sn->names,
            (size_t)nc * sizeof(const char *));
        if (!nn) return 0;
        sn->names = nn;
        sn->cap = nc;
    }
    sn->names[sn->n++] = name;
    return 1;
}

static int bnd_slot_names_index(const BndSlotNames *sn, const char *name) {
    if (!sn || !name) return -1;
    for (int i = 0; i < sn->n; i++)
        if (strcmp(sn->names[i], name) == 0) return i;
    return -1;
}

typedef struct {
    BndTState *ts;
    unsigned char *tv;
    BndTState *ss;
    unsigned char *sa; /* 0 absent, 1 present */
    unsigned char *sm; /* maybe uninitialized */
    BndLVal *tlist; /* per-temp bounded List of Text state */
    BndLVal *slist; /* per-slot bounded List of Text state */
    unsigned long long *lorig; /* element origin union indexed by list id */
    unsigned char *lvalid;     /* list id has origin state */
    unsigned char *lxok;       /* per list id: exact per-index table valid */
    int *llen;                 /* per list id: static length when lxok */
    unsigned long long *lexact; /* nt * BND_LIST_ORIGIN_EXACT_MAX origins */
    BndCVal *tcoll; /* per-temp bounded Map/Set state */
    BndCVal *scoll; /* per-slot bounded Map/Set state */
    unsigned char *frozen; /* identity is active repeat-each snapshot */
    int max_temp;
    int n_slots;
} BndState;

static int bnd_state_alloc(BndState *st, int max_temp, int n_slots) {
    memset(st, 0, sizeof(*st));
    st->max_temp = max_temp;
    st->n_slots = n_slots;
    size_t nt = max_temp >= 0 ? (size_t)max_temp + 1 : 0;
    size_t ns = n_slots > 0 ? (size_t)n_slots : 0;
    if (nt) {
        st->ts = (BndTState *)calloc(nt, sizeof(BndTState));
        st->tv = (unsigned char *)calloc(nt, 1);
        st->tlist = (BndLVal *)calloc(nt, sizeof(BndLVal));
        st->lorig = (unsigned long long *)calloc(nt, sizeof(unsigned long long));
        st->lvalid = (unsigned char *)calloc(nt, 1);
        st->lxok = (unsigned char *)calloc(nt, 1);
        st->llen = (int *)calloc(nt, sizeof(int));
        if (nt <= (size_t)-1 /
                       (sizeof(unsigned long long) * BND_LIST_ORIGIN_EXACT_MAX))
            st->lexact = (unsigned long long *)calloc(
                nt * BND_LIST_ORIGIN_EXACT_MAX, sizeof(unsigned long long));
        st->tcoll = (BndCVal *)calloc(nt, sizeof(BndCVal));
        st->frozen = (unsigned char *)calloc(nt, 1);
    }
    if (ns) {
        st->ss = (BndTState *)calloc(ns, sizeof(BndTState));
        st->sa = (unsigned char *)calloc(ns, 1);
        st->sm = (unsigned char *)calloc(ns, 1);
        st->slist = (BndLVal *)calloc(ns, sizeof(BndLVal));
        st->scoll = (BndCVal *)calloc(ns, sizeof(BndCVal));
    }
    if ((nt && (!st->ts || !st->tv || !st->tlist || !st->lorig ||
                !st->lvalid || !st->lxok || !st->llen || !st->lexact ||
                !st->tcoll || !st->frozen)) ||
        (ns && (!st->ss || !st->sa || !st->sm || !st->slist ||
                !st->scoll))) {
        free(st->ts); free(st->tv);
        free(st->ss); free(st->sa); free(st->sm);
        free(st->tlist); free(st->slist);
        free(st->lorig); free(st->lvalid);
        free(st->lxok); free(st->llen); free(st->lexact);
        free(st->tcoll); free(st->scoll); free(st->frozen);
        memset(st, 0, sizeof(*st));
        return 0;
    }
    return 1;
}

static void bnd_state_free(BndState *st) {
    if (!st) return;
    free(st->ts); free(st->tv);
    free(st->ss); free(st->sa); free(st->sm);
    free(st->tlist); free(st->slist);
    free(st->lorig); free(st->lvalid);
    free(st->lxok); free(st->llen); free(st->lexact);
    free(st->tcoll); free(st->scoll); free(st->frozen);
    memset(st, 0, sizeof(*st));
}

static int bnd_state_copy(BndState *dst, const BndState *src) {
    free(dst->ts); free(dst->tv);
    free(dst->ss); free(dst->sa); free(dst->sm);
    free(dst->tlist); free(dst->slist);
    free(dst->lorig); free(dst->lvalid);
    free(dst->lxok); free(dst->llen); free(dst->lexact);
    free(dst->tcoll); free(dst->scoll); free(dst->frozen);
    memset(dst, 0, sizeof(*dst));
    if (!bnd_state_alloc(dst, src->max_temp, src->n_slots)) return 0;
    size_t nt = src->max_temp >= 0 ? (size_t)src->max_temp + 1 : 0;
    size_t ns = (size_t)src->n_slots;
    if (nt) {
        memcpy(dst->ts, src->ts, nt * sizeof(BndTState));
        memcpy(dst->tv, src->tv, nt);
        memcpy(dst->tlist, src->tlist, nt * sizeof(BndLVal));
        memcpy(dst->lorig, src->lorig, nt * sizeof(unsigned long long));
        memcpy(dst->lvalid, src->lvalid, nt);
        memcpy(dst->lxok, src->lxok, nt);
        memcpy(dst->llen, src->llen, nt * sizeof(int));
        memcpy(dst->lexact, src->lexact,
               nt * BND_LIST_ORIGIN_EXACT_MAX * sizeof(unsigned long long));
        memcpy(dst->tcoll, src->tcoll, nt * sizeof(BndCVal));
        memcpy(dst->frozen, src->frozen, nt);
    }
    if (ns) {
        memcpy(dst->ss, src->ss, ns * sizeof(BndTState));
        memcpy(dst->sa, src->sa, ns);
        memcpy(dst->sm, src->sm, ns);
        memcpy(dst->slist, src->slist, ns * sizeof(BndLVal));
        memcpy(dst->scoll, src->scoll, ns * sizeof(BndCVal));
    }
    return 1;
}

static int bnd_list_exact_valid(const BndState *st, int id) {
    return st && id >= 0 && id <= st->max_temp && st->lxok && st->lxok[id] &&
           st->llen[id] >= 0 && st->llen[id] <= BND_LIST_ORIGIN_EXACT_MAX;
}

static unsigned long long bnd_list_exact_union(const BndState *st, int id) {
    unsigned long long u = 0;
    if (!bnd_list_exact_valid(st, id)) return 0;
    const unsigned long long *tab =
        st->lexact + (size_t)id * BND_LIST_ORIGIN_EXACT_MAX;
    for (int i = 0; i < st->llen[id]; i++) u |= tab[i];
    return u;
}

static void bnd_list_exact_recompute(BndState *st, int id) {
    if (bnd_list_exact_valid(st, id))
        st->lorig[id] = bnd_list_exact_union(st, id);
}

static void bnd_list_exact_drop(BndState *st, int id) {
    if (st && id >= 0 && id <= st->max_temp) {
        if (st->lxok) st->lxok[id] = 0;
        if (st->llen) st->llen[id] = -1;
    }
}



static int bnd_tstate_merge(BndTState *d, const BndTState *s) {
    int changed = 0;
    unsigned long long no = d->origins | s->origins;
    if (no != d->origins) { d->origins = no; changed = 1; }
    unsigned char nd;
    if (d->desc == 0) nd = s->desc;
    else if (s->desc == 0 || s->desc == d->desc) nd = d->desc;
    else nd = BND_DESC_FRAME;
    if (nd != d->desc) { d->desc = nd; changed = 1; }
    if (s->scope > d->scope) { d->scope = s->scope; changed = 1; }
    if (s->reused > d->reused) { d->reused = s->reused; changed = 1; }
    return changed;
}

static int bnd_tstate_known(const BndTState *s) {
    return s && s->origins != 0 && (s->origins & BND_ORIG_UNKNOWN) == 0;
}

static void bnd_state_temp_set_full(BndState *st, int t,
                                    unsigned long long origins,
                                    unsigned char desc, unsigned char scope,
                                    unsigned char reused) {
    if (!st || t < 0 || t > st->max_temp || !st->ts) return;
    st->tv[t] = 1;
    st->ts[t].origins = origins;
    st->ts[t].desc = desc;
    st->ts[t].scope = scope;
    st->ts[t].reused = reused;
}

static void bnd_state_temp_set(BndState *st, int t,
                               unsigned long long origins,
                               unsigned char desc, unsigned char scope) {
    bnd_state_temp_set_full(st, t, origins, desc, scope, 0);
}

static BndTState *bnd_state_temp(BndState *st, int t) {
    if (!st || t < 0 || t > st->max_temp || !st->tv || !st->tv[t])
        return NULL;
    return &st->ts[t];
}

static void bnd_state_temp_clear(BndState *st, int t) {
    if (st && t >= 0 && t <= st->max_temp && st->tv) st->tv[t] = 0;
}

static void bnd_state_tlist_clear(BndState *st, int t) {
    if (st && t >= 0 && t <= st->max_temp && st->tlist)
        bnd_val_clear(&st->tlist[t]);
}

static int bnd_join_state(const IrFunction *fn, const BndSlotNames *sn,
                          BndState *dst, const BndState *src,
                          const BndState *initial, int loop_region,
                          const char *target_label, BndCtx *ctx,
                          int *changed) {
    (void)sn; (void)initial; (void)loop_region;
    if (!dst || !src) return 1;
    if (dst->n_slots != src->n_slots || dst->max_temp != src->max_temp)
        return 1;
    for (int i = 0; i < dst->n_slots; i++) {
        int da = dst->sa[i], sa = src->sa[i];
        if (!da && !sa) continue;
        if (da && sa) {
            if (bnd_tstate_merge(&dst->ss[i], &src->ss[i])) *changed = 1;
            if (!dst->sm[i] && src->sm[i]) { dst->sm[i] = 1; *changed = 1; }
            continue;
        }
        /* One path has the Text slot and the other does not. Track the merged
         * value as possibly uninitialized; a later load rejects with
         * text-lifetime-conflict unless a store overwrites the slot first. */
        if (!da && sa) {
            dst->sa[i] = 1;
            dst->sm[i] = 1;
            dst->ss[i] = src->ss[i];
            *changed = 1;
        } else {
            if (!dst->sm[i]) { dst->sm[i] = 1; *changed = 1; }
        }
    }
    for (int t = 0; t <= dst->max_temp; t++) {
        int dt = dst->tv[t], stv = src->tv[t];
        if (!dt && stv) {
            dst->tv[t] = 1;
            dst->ts[t] = src->ts[t];
            *changed = 1;
            continue;
        }
        if (dt && stv) {
            if (bnd_tstate_merge(&dst->ts[t], &src->ts[t])) *changed = 1;
        }
    }
    /* Bounded List of Text origin state (per list id) and value states. */
    for (int t = 0; t <= dst->max_temp; t++) {
        if (!src->lvalid[t]) continue;
        if (!dst->lvalid[t]) {
            dst->lvalid[t] = 1;
            dst->lorig[t] = src->lorig[t];
            dst->lxok[t] = src->lxok[t];
            dst->llen[t] = src->llen[t];
            if (src->lxok[t])
                memcpy(dst->lexact + (size_t)t * BND_LIST_ORIGIN_EXACT_MAX,
                       src->lexact + (size_t)t * BND_LIST_ORIGIN_EXACT_MAX,
                       BND_LIST_ORIGIN_EXACT_MAX * sizeof(unsigned long long));
            *changed = 1;
        } else {
            unsigned long long no = dst->lorig[t] | src->lorig[t];
            if (no != dst->lorig[t]) { dst->lorig[t] = no; *changed = 1; }
            int dx = bnd_list_exact_valid(dst, t);
            int sx = bnd_list_exact_valid(src, t);
            if (dx && sx && dst->llen[t] == src->llen[t]) {
                unsigned long long *dt =
                    dst->lexact + (size_t)t * BND_LIST_ORIGIN_EXACT_MAX;
                const unsigned long long *sxt =
                    src->lexact + (size_t)t * BND_LIST_ORIGIN_EXACT_MAX;
                for (int i = 0; i < dst->llen[t]; i++) {
                    unsigned long long nv = dt[i] | sxt[i];
                    if (nv != dt[i]) { dt[i] = nv; *changed = 1; }
                }
            } else if (dst->lxok[t]) {
                /* Shape/length differs or the other path is non-exact:
                 * fall back to the whole-list union. */
                bnd_list_exact_drop(dst, t);
                *changed = 1;
            }
        }
    }
    for (int t = 0; t <= dst->max_temp; t++) {
        if (!bnd_alt_merge(fn, &dst->tlist[t], &src->tlist[t], 1,
                           "List of Text temp", target_label, ctx, changed))
            return 0;
    }
    for (int i = 0; i < dst->n_slots; i++) {
        if (!bnd_alt_merge(fn, &dst->slist[i], &src->slist[i], 1,
                           "List of Text slot", target_label, ctx, changed))
            return 0;
    }
    /* Bounded Map/Set identity state and active snapshot set. */
    for (int t = 0; t <= dst->max_temp; t++) {
        if (src->frozen[t] && !dst->frozen[t]) {
            dst->frozen[t] = 1;
            *changed = 1;
        }
    }
    for (int t = 0; t <= dst->max_temp; t++) {
        if (!bnd_alt_merge(fn, &dst->tcoll[t], &src->tcoll[t], 0,
                           "Map/Set temp", target_label, ctx, changed))
            return 0;
    }
    for (int i = 0; i < dst->n_slots; i++) {
        if (!bnd_alt_merge(fn, &dst->scoll[i], &src->scoll[i], 0,
                           "Map/Set slot", target_label, ctx, changed))
            return 0;
    }
    return 1;
}

typedef struct {
    const IrModule *m;
    const IrFunction *fn;
    SuruType *ttypes;
    int max_temp;
    BndSlotNames slots;
    int entry_bi;
    int *loop_header;
    int *loop_related;
    const IrInstr **tdef; /* defining instruction per temp */
    unsigned char *in_cycle; /* per block: block can reach itself */
    int cur_bi; /* current block during transfer */
} BndCfg;

static void bnd_cfg_free(BndCfg *c) {
    free(c->ttypes);
    free((void *)c->slots.names);
    free(c->loop_header);
    free(c->loop_related);
    free(c->tdef);
    free(c->in_cycle);
    memset(c, 0, sizeof(*c));
}

static int bnd_cfg_temp_cycles(const IrFunction *fn, int start) {
    int nb = fn->n_blocks;
    if (nb <= 0 || start < 0 || start >= nb) return 0;
    unsigned char *vis = (unsigned char *)calloc((size_t)nb, 1);
    int *stack = (int *)malloc((size_t)nb * sizeof(int));
    if (!vis || !stack) { free(vis); free(stack); return -1; }
    int top = 0;
    const IrBlock *sb = &fn->blocks[start];
    if (sb->n_instrs > 0) {
        const IrInstr *last = &sb->instrs[sb->n_instrs - 1];
        if (last->op == IR_BR) {
            int t = bnd_block_index(fn, last->target);
            if (t == start) { free(vis); free(stack); return 1; }
            if (t >= 0 && t < nb) stack[top++] = t;
        } else if (last->op == IR_BR_COND) {
            int t = bnd_block_index(fn, last->target);
            int t2 = bnd_block_index(fn, last->target2);
            if (t == start || t2 == start) { free(vis); free(stack); return 1; }
            if (t >= 0 && t < nb) stack[top++] = t;
            if (t2 >= 0 && t2 < nb && top < nb) stack[top++] = t2;
        }
    }
    while (top > 0) {
        int bi = stack[--top];
        if (bi == start) { free(vis); free(stack); return 1; }
        if (bi < 0 || bi >= nb || vis[bi]) continue;
        vis[bi] = 1;
        const IrBlock *blk = &fn->blocks[bi];
        if (blk->n_instrs <= 0) continue;
        const IrInstr *last = &blk->instrs[blk->n_instrs - 1];
        if (last->op == IR_BR) {
            int t = bnd_block_index(fn, last->target);
            if (t == start) { free(vis); free(stack); return 1; }
            if (t >= 0 && t < nb && top < nb) stack[top++] = t;
        } else if (last->op == IR_BR_COND) {
            int t = bnd_block_index(fn, last->target);
            int t2 = bnd_block_index(fn, last->target2);
            if (t == start || t2 == start) { free(vis); free(stack); return 1; }
            if (t >= 0 && t < nb && top < nb) stack[top++] = t;
            if (t2 >= 0 && t2 < nb && top < nb) stack[top++] = t2;
        }
    }
    free(vis);
    free(stack);
    return 0;
}

static int bnd_cfg_snapshot_operand(const BndCfg *c, int temp) {
    if (!c || temp < 0 || temp > c->max_temp || !c->tdef ||
        !c->tdef[temp])
        return 0;
    const IrInstr *d = c->tdef[temp];
    return d->op == IR_LOAD && d->target &&
           strncmp(d->target, "$each_snapshot", 14) == 0;
}

static SuruType bnd_cfg_temp_type(const BndCfg *c, int t) {
    if (!c || t < 0 || t > c->max_temp || !c->ttypes) return TYPE_NONE;
    return c->ttypes[t];
}

static int bnd_cfg_build(const IrModule *m, const IrFunction *fn, BndCfg *c) {
    memset(c, 0, sizeof(*c));
    c->m = m;
    c->fn = fn;
    c->cur_bi = -1;
    c->max_temp = -1;
    for (int bi = 0; bi < fn->n_blocks; bi++) {
        const IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++) {
            const IrInstr *in = &blk->instrs[k];
            if (in->dest > c->max_temp) c->max_temp = in->dest;
            if (in->a_temp > c->max_temp) c->max_temp = in->a_temp;
            if (in->b_temp > c->max_temp) c->max_temp = in->b_temp;
            for (int a = 0; a < in->n_args; a++)
                if (in->arg_temps[a] > c->max_temp)
                    c->max_temp = in->arg_temps[a];
        }
    }
    if (c->max_temp >= 0) {
        c->ttypes = (SuruType *)calloc((size_t)c->max_temp + 1,
                                       sizeof(SuruType));
        c->tdef = (const IrInstr **)calloc((size_t)c->max_temp + 1,
                                           sizeof(const IrInstr *));
        if (!c->ttypes || !c->tdef) return 0;
        for (int bi = 0; bi < fn->n_blocks; bi++) {
            const IrBlock *blk = &fn->blocks[bi];
            for (int k = 0; k < blk->n_instrs; k++) {
                const IrInstr *in = &blk->instrs[k];
                if (in->dest >= 0 && in->dest <= c->max_temp) {
                    c->ttypes[in->dest] = in->dest_type;
                    c->tdef[in->dest] = in;
                }
            }
        }
    }
    for (int p = 0; p < fn->n_params; p++) {
        if (!bnd_slot_names_add(&c->slots, fn->params[p].name)) return 0;
    }
    for (int bi = 0; bi < fn->n_blocks; bi++) {
        const IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++) {
            const IrInstr *in = &blk->instrs[k];
            switch (in->op) {
                case IR_LOAD:
                case IR_STORE:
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
                    if (in->target &&
                        !bnd_slot_names_add(&c->slots, in->target))
                        return 0;
                    break;
                default:
                    break;
            }
        }
    }
    c->entry_bi = bnd_block_index(fn, "entry");
    if (c->entry_bi < 0) c->entry_bi = 0;
    int nb = fn->n_blocks > 0 ? fn->n_blocks : 1;
    c->loop_header = (int *)calloc((size_t)nb, sizeof(int));
    c->loop_related = (int *)calloc((size_t)nb, sizeof(int));
    c->in_cycle = (unsigned char *)calloc((size_t)nb, 1);
    if (!c->loop_header || !c->loop_related || !c->in_cycle) return 0;
    for (int bi = 0; bi < fn->n_blocks; bi++) {
        int cyc = bnd_cfg_temp_cycles(fn, bi);
        if (cyc < 0) return 0;
        c->in_cycle[bi] = (unsigned char)cyc;
    }
    for (int bi = 0; bi < fn->n_blocks; bi++) {
        const IrBlock *blk = &fn->blocks[bi];
        if (blk->n_instrs <= 0) continue;
        const IrInstr *last = &blk->instrs[blk->n_instrs - 1];
        if (last->op == IR_BR) {
            int t = bnd_block_index(fn, last->target);
            if (t >= 0 && t <= bi) c->loop_header[t] = 1;
        } else if (last->op == IR_BR_COND) {
            int t = bnd_block_index(fn, last->target);
            int t2 = bnd_block_index(fn, last->target2);
            if (t >= 0 && t <= bi) c->loop_header[t] = 1;
            if (t2 >= 0 && t2 <= bi) c->loop_header[t2] = 1;
        }
    }
    for (int bi = 0; bi < fn->n_blocks; bi++)
        c->loop_related[bi] = c->loop_header[bi];
    int rel_changed = 1;
    while (rel_changed) {
        rel_changed = 0;
        for (int bi = 0; bi < fn->n_blocks; bi++) {
            if (!c->loop_related[bi]) continue;
            const IrBlock *blk = &fn->blocks[bi];
            if (blk->n_instrs <= 0) continue;
            const IrInstr *last = &blk->instrs[blk->n_instrs - 1];
            int t = -1, t2 = -1;
            if (last->op == IR_BR) t = bnd_block_index(fn, last->target);
            else if (last->op == IR_BR_COND) {
                t = bnd_block_index(fn, last->target);
                t2 = bnd_block_index(fn, last->target2);
            }
            if (t >= 0 && t < fn->n_blocks && !c->loop_related[t]) {
                c->loop_related[t] = 1; rel_changed = 1;
            }
            if (t2 >= 0 && t2 < fn->n_blocks && !c->loop_related[t2]) {
                c->loop_related[t2] = 1; rel_changed = 1;
            }
        }
    }
    return 1;
}

static int bnd_cfg_transfer(const BndCfg *c, const BndSummary *sums,
                            const IrBlock *blk, BndState *st,
                            unsigned long long *ret_accum, int collect,
                            int strict, BndCtx *ctx) {
    const IrModule *m = c->m;
    const IrFunction *fn = c->fn;
    int ok = 1;
    for (int k = 0; k < blk->n_instrs && ok; k++) {
        const IrInstr *in = &blk->instrs[k];
        bnd_ctx_site(ctx, fn, in);
        if (in->op == IR_CONST_TEXT) {
            bnd_state_temp_set(st, in->dest, 1ULL << BND_O_STATIC,
                               BND_DESC_STATIC, BND_SCOPE_ORD);
            continue;
        }
        if (in->op == IR_GLOBAL_LOAD &&
            bnd_is_text_type(in->dest_type)) {
            bnd_state_temp_set(st, in->dest, 1ULL << BND_O_STATIC,
                               BND_DESC_STATIC, BND_SCOPE_ORD);
            continue;
        }
        if (in->op == IR_MAP_MAKE || in->op == IR_SET_MAKE ||
            in->op == IR_SET_UNION || in->op == IR_SET_INTERSECTION ||
            in->op == IR_SET_DIFFERENCE) {
            if (in->dest >= 0 && in->dest <= st->max_temp && st->tcoll) {
                bnd_val_set_single(&st->tcoll[in->dest], in->dest);
            }
            continue;
        }
        if (in->op == IR_LOAD &&
            (bnd_is_scalar_map(in->a_type) ||
             bnd_is_scalar_set(in->a_type) ||
             bnd_is_scalar_map(in->dest_type) ||
             bnd_is_scalar_set(in->dest_type))) {
            int si = bnd_slot_names_index(&c->slots, in->target);
            if (si < 0 || !st->scoll ||
                !bnd_val_present(&st->scoll[si]) ||
                !bnd_val_present_in_range(&st->scoll[si], st->max_temp)) {
                if (!strict) {
                    if (st->tcoll && in->dest >= 0 &&
                        in->dest <= st->max_temp) {
                        bnd_val_clear(&st->tcoll[in->dest]);
                    }
                    continue;
                }
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: load of Map/Set with unknown bounded storage '%s'",
                    fn->name, in->line, in->target ? in->target : "?");
                break;
            }
            if (in->dest >= 0 && in->dest <= st->max_temp && st->tcoll)
                st->tcoll[in->dest] = st->scoll[si];
            continue;
        }
        if (in->op == IR_STORE &&
            (bnd_is_scalar_map(in->a_type) ||
             bnd_is_scalar_set(in->a_type))) {
            int si = bnd_slot_names_index(&c->slots, in->target);
            BndCVal *tv = (st->tcoll && in->a_temp >= 0 &&
                           in->a_temp <= st->max_temp)
                              ? &st->tcoll[in->a_temp] : NULL;
            if (!tv || !bnd_val_present(tv) ||
                !bnd_val_present_in_range(tv, st->max_temp)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: storing Map/Set with unknown bounded lifetime",
                    fn->name, in->line);
                break;
            }
            if (!in->target ||
                !bnd_is_bounded_slot_name(fn, in->target, 1)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "storage-escape",
                    "function '%s' line %d: Map/Set storage escape on store",
                    fn->name, in->line);
                break;
            }
            if (si < 0 || !st->scoll) {
                ok = bnd_fail(ctx, "verification-oom",
                    "function '%s': missing Map/Set slot state", fn->name);
                break;
            }
            st->scoll[si] = *tv;
            if (strncmp(in->target, "$each_snapshot", 14) == 0 && st->frozen) {
                for (int a = 0; a < tv->n_alt; a++) {
                    int pid = tv->ids[a];
                    if (pid >= 0 && pid <= st->max_temp)
                        st->frozen[pid] = 1;
                }
            }
            continue;
        }
        if (in->op == IR_COLLECTION_RELEASE &&
            (bnd_is_scalar_map(in->a_type) ||
             bnd_is_scalar_set(in->a_type))) {
            int si = bnd_slot_names_index(&c->slots, in->target);
            if (si >= 0 && st->scoll) {
                if (bnd_val_present(&st->scoll[si]) && st->frozen &&
                    in->target &&
                    strncmp(in->target, "$each_snapshot", 14) == 0) {
                    for (int a = 0; a < st->scoll[si].n_alt; a++) {
                        int rid = st->scoll[si].ids[a];
                        if (rid >= 0 && rid <= st->max_temp)
                            st->frozen[rid] = 0;
                    }
                }
                bnd_val_clear(&st->scoll[si]);
            }
            continue;
        }
        if (in->op == IR_MAP_INSERT || in->op == IR_MAP_REPLACE ||
            in->op == IR_MAP_REMOVE || in->op == IR_SET_ADD ||
            in->op == IR_SET_DISCARD) {
            int si = bnd_slot_names_index(&c->slots, in->target);
            if (si < 0 || !st->scoll ||
                !bnd_val_present(&st->scoll[si]) ||
                !bnd_val_present_in_range(&st->scoll[si], st->max_temp)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: bounded Map/Set mutation requires known storage '%s'",
                    fn->name, in->line, in->target ? in->target : "?");
                break;
            }
            int frozen_any = 0;
            if (st->frozen) {
                for (int a = 0; a < st->scoll[si].n_alt; a++) {
                    int id = st->scoll[si].ids[a];
                    if (id >= 0 && id <= st->max_temp && st->frozen[id])
                        frozen_any = 1;
                }
            }
            if (frozen_any) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "storage-escape",
                    "function '%s' line %d: mutation of a Map/Set during iteration is forbidden",
                    fn->name, in->line);
                break;
            }
            continue;
        }
        if (in->op == IR_MAP_GET || in->op == IR_MAP_CONTAINS ||
            in->op == IR_MAP_KEY_AT || in->op == IR_MAP_SORTED_KEYS ||
            in->op == IR_SET_CONTAINS ||
            in->op == IR_SET_AT || in->op == IR_SET_SORTED ||
            in->op == IR_LIST_LEN) {
            if (!(bnd_is_scalar_map(in->a_type) ||
                  bnd_is_scalar_set(in->a_type)))
                goto bnd_cfg_not_mapset;
            BndCVal *cv = (st->tcoll && in->a_temp >= 0 &&
                           in->a_temp <= st->max_temp)
                              ? &st->tcoll[in->a_temp] : NULL;
            if (!cv || !bnd_val_present(cv) ||
                !bnd_val_present_in_range(cv, st->max_temp)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: bounded Map/Set read requires known provenance",
                    fn->name, in->line);
                break;
            }
            continue;
        }
        if (in->op == IR_BINOP &&
            (bnd_is_scalar_map(in->a_type) ||
             bnd_is_scalar_set(in->a_type))) {
            BndCVal *av = (st->tcoll && in->a_temp >= 0 &&
                           in->a_temp <= st->max_temp)
                              ? &st->tcoll[in->a_temp] : NULL;
            BndCVal *bv = (st->tcoll && in->b_temp >= 0 &&
                           in->b_temp <= st->max_temp)
                              ? &st->tcoll[in->b_temp] : NULL;
            if (!bnd_val_present(av) ||
                !bnd_val_present_in_range(av, st->max_temp) ||
                !bnd_val_present(bv) ||
                !bnd_val_present_in_range(bv, st->max_temp)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: Map/Set equality with unknown provenance",
                    fn->name, in->line);
                break;
            }
            continue;
        }
    bnd_cfg_not_mapset:
        if (in->op == IR_LOAD &&
            (bnd_is_text_type(in->a_type) ||
             bnd_is_text_type(in->dest_type))) {
            int si = bnd_slot_names_index(&c->slots, in->target);
            if (si < 0 || !st->sa[si]) {
                if (!strict) { bnd_state_temp_clear(st, in->dest); continue; }
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: load of Text with unknown bounded storage '%s'",
                    fn->name, in->line, in->target ? in->target : "?");
                break;
            }
            if (st->sm[si]) {
                if (!strict) { bnd_state_temp_clear(st, in->dest); continue; }
                ok = bnd_fail(ctx, "text-lifetime-conflict",
                    "function '%s' line %d: load of possibly uninitialized Text binding '%s'",
                    fn->name, in->line, in->target ? in->target : "?");
                break;
            }
            bnd_state_temp_set_full(st, in->dest, st->ss[si].origins,
                                    st->ss[si].desc, st->ss[si].scope,
                                    st->ss[si].reused);
            continue;
        }
        if (in->op == IR_STORE && bnd_is_text_type(in->a_type)) {
            BndTState *tv = bnd_state_temp(st, in->a_temp);
            int si = bnd_slot_names_index(&c->slots, in->target);
            if (!tv || (tv->origins & BND_ORIG_UNKNOWN) || tv->origins == 0) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: storing Text with unknown provenance",
                    fn->name, in->line);
                break;
            }
            if (!in->target ||
                !bnd_is_bounded_slot_name(fn, in->target, 1)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "storage-escape",
                    "function '%s' line %d: Text storage escape on store",
                    fn->name, in->line);
                break;
            }
            if (si < 0) {
                ok = bnd_fail(ctx, "verification-oom",
                    "function '%s': missing Text slot state", fn->name);
                break;
            }
            if (tv->scope == BND_SCOPE_ITER && st->sa[si] &&
                st->ss[si].scope != BND_SCOPE_ITER) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "storage-escape",
                    "function '%s' line %d: iteration Text view escapes its temporary scope",
                    fn->name, in->line);
                break;
            }
            st->sa[si] = 1;
            st->sm[si] = 0;
            st->ss[si] = *tv;
            continue;
        }
        if (in->op == IR_TEXT_AT) {
            BndTState *src = bnd_state_temp(st, in->a_temp);
            if (!bnd_tstate_known(src)) {
                if (!strict) { bnd_state_temp_clear(st, in->dest); continue; }
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: bounded Text at requires Text source",
                    fn->name, in->line);
                break;
            }
            bnd_state_temp_set_full(st, in->dest, src->origins,
                                    BND_DESC_FRAME, src->scope, src->reused);
            continue;
        }
        if (in->op == IR_TEXT_CHAR_AT_BYTE) {
            BndTState *src = bnd_state_temp(st, in->a_temp);
            if (!bnd_tstate_known(src)) {
                if (!strict) { bnd_state_temp_clear(st, in->dest); continue; }
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: Text iteration requires Text source",
                    fn->name, in->line);
                break;
            }
            bnd_state_temp_set(st, in->dest, src->origins, BND_DESC_FRAME,
                               BND_SCOPE_ITER);
            continue;
        }
        if (in->op == IR_TEXT_BYTE_LEN || in->op == IR_TEXT_ADVANCE) {
            BndTState *src = bnd_state_temp(st, in->a_temp);
            if (!bnd_tstate_known(src) && strict) {
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: Text operation requires known Text source",
                    fn->name, in->line);
                break;
            }
            continue;
        }
        if (in->op == IR_TEXT_JOIN) {
            BndTState *a = bnd_state_temp(st, in->a_temp);
            BndTState *b = bnd_state_temp(st, in->b_temp);
            if (!bnd_tstate_known(a) || !bnd_tstate_known(b)) {
                if (!strict) { bnd_state_temp_clear(st, in->dest); continue; }
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: bounded Text join requires known Text sources",
                    fn->name, in->line);
                break;
            }
            {
                unsigned char cyc = (c->cur_bi >= 0 &&
                    c->cur_bi < c->fn->n_blocks && c->in_cycle &&
                    c->in_cycle[c->cur_bi]) ? 1 : 0;
                bnd_state_temp_set_full(st, in->dest, 1ULL << BND_O_LOCAL,
                                        BND_DESC_FRAME, BND_SCOPE_ORD, cyc);
            }
            continue;
        }
        if (in->op == IR_TEXT_OF) {
            if (bnd_is_text_type(in->a_type)) {
                BndTState *src = bnd_state_temp(st, in->a_temp);
                if (!bnd_tstate_known(src)) {
                    if (!strict) { bnd_state_temp_clear(st, in->dest); continue; }
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: Text conversion requires bounded Text source",
                        fn->name, in->line);
                    break;
                }
                bnd_state_temp_set_full(st, in->dest, src->origins,
                                        BND_DESC_FRAME, src->scope,
                                        src->reused);
            } else {
                unsigned char cyc = (c->cur_bi >= 0 &&
                    c->cur_bi < c->fn->n_blocks && c->in_cycle &&
                    c->in_cycle[c->cur_bi]) ? 1 : 0;
                bnd_state_temp_set_full(st, in->dest, 1ULL << BND_O_LOCAL,
                                        BND_DESC_FRAME, BND_SCOPE_ORD, cyc);
            }
            continue;
        }
        if (in->op == IR_SHOW && bnd_is_text_type(in->a_type)) {
            BndTState *src = bnd_state_temp(st, in->a_temp);
            if (!bnd_tstate_known(src) && strict) {
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: show Text with unknown provenance",
                    fn->name, in->line);
                break;
            }
            continue;
        }
        if (in->op == IR_LIST_LEN && bnd_is_text_type(in->a_type)) {
            BndTState *src = bnd_state_temp(st, in->a_temp);
            if (!bnd_tstate_known(src) && strict) {
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: Text length with unknown provenance",
                    fn->name, in->line);
                break;
            }
            continue;
        }
        if (in->op == IR_BINOP && bnd_is_text_type(in->a_type)) {
            int bok = 1;
            if (in->a_temp >= 0) {
                BndTState *a = bnd_state_temp(st, in->a_temp);
                if (!bnd_tstate_known(a)) bok = 0;
            }
            BndTState *b = bnd_state_temp(st, in->b_temp);
            if (!bnd_tstate_known(b)) bok = 0;
            if (!bok && strict) {
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: Text equality with unknown provenance",
                    fn->name, in->line);
                break;
            }
            continue;
        }
        if (in->op == IR_LIST_MAKE && bnd_is_text_list(in->dest_type)) {
            int id = in->dest;
            unsigned long long origins = 0;
            int bad = 0;
            for (int a = 0; a < in->n_args && !bad; a++) {
                BndTState *as = bnd_state_temp(st, in->arg_temps[a]);
                if (!bnd_tstate_known(as)) {
                    if (strict) {
                        ok = bnd_fail(ctx, "unknown-storage",
                            "function '%s' line %d: bounded List of Text element has unknown provenance",
                            fn->name, in->line);
                        break;
                    }
                    bad = 1;
                    break;
                }
                if (as->scope == BND_SCOPE_ITER) {
                    if (strict) {
                        ok = bnd_fail(ctx, "storage-escape",
                            "function '%s' line %d: iteration Text view cannot be stored in a List of Text",
                            fn->name, in->line);
                        break;
                    }
                    bad = 1;
                    break;
                }
                if ((as->origins & (1ULL << BND_O_LOCAL)) && as->reused) {
                    if (strict) {
                        ok = bnd_fail(ctx, "storage-escape",
                            "function '%s' line %d: loop-reused local Text buffer cannot be stored in a List of Text",
                            fn->name, in->line);
                        break;
                    }
                    bad = 1;
                    break;
                }
                origins |= as->origins;
            }
            if (!ok) break;
            if (bad) { bnd_state_tlist_clear(st, id); continue; }
            if (id >= 0 && id <= st->max_temp) {
                st->lvalid[id] = 1;
                st->lorig[id] = origins;
                st->lxok[id] = 0;
                st->llen[id] = -1;
                if (in->n_args >= 0 &&
                    in->n_args <= BND_LIST_ORIGIN_EXACT_MAX) {
                    st->lxok[id] = 1;
                    st->llen[id] = in->n_args;
                    unsigned long long *tab =
                        st->lexact + (size_t)id * BND_LIST_ORIGIN_EXACT_MAX;
                    for (int a = 0; a < in->n_args; a++) {
                        BndTState *as = bnd_state_temp(st, in->arg_temps[a]);
                        tab[a] = as ? as->origins : 0;
                    }
                    bnd_list_exact_recompute(st, id);
                }
                bnd_val_set_single(&st->tlist[id], id);
            }
            continue;
        }
        if ((in->op == IR_LOAD &&
             (bnd_is_text_list(in->a_type) ||
              bnd_is_text_list(in->dest_type)))) {
            int si = bnd_slot_names_index(&c->slots, in->target);
            if (si < 0 || !bnd_val_present(&st->slist[si]) ||
                !bnd_val_present_in_range(&st->slist[si], st->max_temp)) {
                if (!strict) {
                    bnd_state_tlist_clear(st, in->dest);
                    continue;
                }
                if (si >= 0 && st->slist[si].state == 2)
                    ok = bnd_fail(ctx, "text-lifetime-conflict",
                        "function '%s' line %d: load of possibly uninitialized List of Text binding '%s'",
                        fn->name, in->line, in->target ? in->target : "?");
                else
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: load of List of Text with unknown bounded storage '%s'",
                        fn->name, in->line, in->target ? in->target : "?");
                break;
            }
            if (in->dest >= 0 && in->dest <= st->max_temp)
                st->tlist[in->dest] = st->slist[si];
            continue;
        }
        if (in->op == IR_STORE && bnd_is_text_list(in->a_type)) {
            int si = bnd_slot_names_index(&c->slots, in->target);
            BndLVal *tv = (in->a_temp >= 0 && in->a_temp <= st->max_temp)
                ? &st->tlist[in->a_temp] : NULL;
            if (!tv || !bnd_val_present(tv) ||
                !bnd_val_present_in_range(tv, st->max_temp)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, (tv && tv->state == 2)
                        ? "text-lifetime-conflict" : "unknown-storage",
                    "function '%s' line %d: storing List of Text with unknown lifetime",
                    fn->name, in->line);
                break;
            }
            if (!in->target ||
                !bnd_is_bounded_slot_name(fn, in->target, 1)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "storage-escape",
                    "function '%s' line %d: List of Text storage escape on store",
                    fn->name, in->line);
                break;
            }
            if (si < 0) {
                ok = bnd_fail(ctx, "verification-oom",
                    "function '%s': missing List of Text slot state", fn->name);
                break;
            }
            st->slist[si] = *tv;
            st->sa[si] = 0;
            st->sm[si] = 0;
            continue;
        }
        if (in->op == IR_LIST_LEN && bnd_is_text_list(in->a_type)) {
            BndLVal *lv = (in->a_temp >= 0 && in->a_temp <= st->max_temp)
                ? &st->tlist[in->a_temp] : NULL;
            if (!bnd_val_present_in_range(lv, st->max_temp)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, (lv && lv->state == 2)
                        ? "text-lifetime-conflict" : "unknown-storage",
                    "function '%s' line %d: List of Text length with unknown provenance",
                    fn->name, in->line);
                break;
            }
            for (int ai = 0; ai < lv->n_alt && ok; ai++) {
                int id = lv->ids[ai];
                if (!st->lvalid[id]) {
                    if (!strict) continue;
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: List of Text length with unknown list state",
                        fn->name, in->line);
                    break;
                }
                if (strict && (st->lorig[id] & BND_ORIG_UNKNOWN)) {
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: List of Text length with unknown element origin",
                        fn->name, in->line);
                    break;
                }
            }
            if (!ok) break;
            continue;
        }
        if (in->op == IR_LIST_AT && bnd_is_text_list(in->a_type)) {
            BndLVal *lv = (in->a_temp >= 0 && in->a_temp <= st->max_temp)
                ? &st->tlist[in->a_temp] : NULL;
            if (!bnd_val_present_in_range(lv, st->max_temp)) {
                if (!strict) { bnd_state_temp_clear(st, in->dest); continue; }
                ok = bnd_fail(ctx, (lv && lv->state == 2)
                        ? "text-lifetime-conflict" : "unknown-storage",
                    "function '%s' line %d: List of Text at requires known bounded list",
                    fn->name, in->line);
                break;
            }
            unsigned long long org = 0;
            int badorg = 0;
            for (int ai = 0; ai < lv->n_alt; ai++) {
                int id = lv->ids[ai];
                if (!st->lvalid[id]) { badorg = 1; continue; }
                if (st->lorig[id] == 0 || (st->lorig[id] & BND_ORIG_UNKNOWN)) {
                    badorg = 1;
                    continue;
                }
                org |= st->lorig[id];
            }
            if (badorg || org == 0 || (org & BND_ORIG_UNKNOWN)) {
                if (!strict) { bnd_state_temp_clear(st, in->dest); continue; }
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: List of Text element has unknown backing origin",
                    fn->name, in->line);
                break;
            }
            unsigned char scope =
                bnd_cfg_snapshot_operand(c, in->a_temp)
                    ? BND_SCOPE_ITER : BND_SCOPE_ORD;
            bnd_state_temp_set_full(st, in->dest, org, BND_DESC_FRAME,
                                    scope, 0);
            continue;
        }
        if ((in->op == IR_LIST_APPEND || in->op == IR_LIST_REPLACE) &&
            bnd_is_text_list(in->a_type)) {
            int si = bnd_slot_names_index(&c->slots, in->target);
            if (si < 0 || !bnd_val_present_in_range(&st->slist[si], st->max_temp)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, (si >= 0 && st->slist[si].state == 2)
                        ? "text-lifetime-conflict" : "unknown-storage",
                    "function '%s' line %d: List of Text mutation requires known bounded list",
                    fn->name, in->line);
                break;
            }
            int vt = (in->op == IR_LIST_REPLACE) ? in->b_temp : in->a_temp;
            BndTState *vs = bnd_state_temp(st, vt);
            if (!bnd_tstate_known(vs)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: bounded List of Text insertion has unknown provenance",
                    fn->name, in->line);
                break;
            }
            if (vs->scope == BND_SCOPE_ITER) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "storage-escape",
                    "function '%s' line %d: iteration Text view cannot be stored in a List of Text",
                    fn->name, in->line);
                break;
            }
            if ((vs->origins & (1ULL << BND_O_LOCAL)) && vs->reused) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "storage-escape",
                    "function '%s' line %d: loop-reused local Text buffer cannot be stored in a List of Text",
                    fn->name, in->line);
                break;
            }
            long long ridx = -1;
            int has_ridx = (in->op == IR_LIST_REPLACE) &&
                           bnd_list_const_index(fn, in->a_temp, &ridx);
            for (int ai = 0; ai < st->slist[si].n_alt && ok; ai++) {
                int id = st->slist[si].ids[ai];
                if (!st->lvalid[id]) {
                    if (!strict) continue;
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: bounded List of Text state is unknown",
                        fn->name, in->line);
                    break;
                }
                if (st->lorig[id] & BND_ORIG_UNKNOWN) {
                    if (strict) {
                        ok = bnd_fail(ctx, "unknown-storage",
                            "function '%s' line %d: bounded List of Text has unknown element origin",
                            fn->name, in->line);
                        break;
                    }
                } else if (in->op == IR_LIST_APPEND) {
                    if (bnd_list_exact_valid(st, id) &&
                        st->llen[id] < BND_LIST_ORIGIN_EXACT_MAX) {
                        st->lexact[(size_t)id * BND_LIST_ORIGIN_EXACT_MAX +
                                   (size_t)st->llen[id]] = vs->origins;
                        st->llen[id]++;
                        bnd_list_exact_recompute(st, id);
                    } else {
                        bnd_list_exact_drop(st, id);
                        st->lorig[id] |= vs->origins;
                    }
                } else {
                    if (bnd_list_exact_valid(st, id) && has_ridx &&
                        ridx < st->llen[id]) {
                        st->lexact[(size_t)id * BND_LIST_ORIGIN_EXACT_MAX +
                                   (size_t)ridx] = vs->origins;
                        bnd_list_exact_recompute(st, id);
                    } else {
                        bnd_list_exact_drop(st, id);
                        st->lorig[id] |= vs->origins;
                    }
                }
            }
            if (!ok) break;
            continue;
        }
        if (in->op == IR_LIST_REMOVE && bnd_is_text_list(in->a_type)) {
            int si = bnd_slot_names_index(&c->slots, in->target);
            if (si < 0 || !bnd_val_present_in_range(&st->slist[si], st->max_temp)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, (si >= 0 && st->slist[si].state == 2)
                        ? "text-lifetime-conflict" : "unknown-storage",
                    "function '%s' line %d: List of Text remove requires known bounded list",
                    fn->name, in->line);
                break;
            }
            long long rm_idx = -1;
            int has_rm_idx = bnd_list_const_index(fn, in->a_temp, &rm_idx);
            for (int ai = 0; ai < st->slist[si].n_alt && ok; ai++) {
                int id = st->slist[si].ids[ai];
                if (!st->lvalid[id]) {
                    if (!strict) continue;
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: List of Text remove has unknown list state",
                        fn->name, in->line);
                    break;
                }
                if (strict && (st->lorig[id] & BND_ORIG_UNKNOWN)) {
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: List of Text remove from list with unknown element origin",
                        fn->name, in->line);
                    break;
                }
                if (bnd_list_exact_valid(st, id)) {
                    if (has_rm_idx && rm_idx < st->llen[id]) {
                        unsigned long long *tab =
                            st->lexact +
                            (size_t)id * BND_LIST_ORIGIN_EXACT_MAX;
                        for (int i = (int)rm_idx; i + 1 < st->llen[id]; i++)
                            tab[i] = tab[i + 1];
                        tab[st->llen[id] - 1] = 0;
                        st->llen[id]--;
                        bnd_list_exact_recompute(st, id);
                    } else {
                        bnd_list_exact_drop(st, id);
                    }
                }
            }
            if (!ok) break;
            continue;
        }
        if (in->op == IR_BINOP && bnd_is_text_list(in->a_type)) {
            int aok = (in->a_temp >= 0 && in->a_temp <= st->max_temp &&
                       bnd_val_present_in_range(&st->tlist[in->a_temp],
                                                st->max_temp));
            int bok = (in->b_temp >= 0 && in->b_temp <= st->max_temp &&
                       bnd_val_present_in_range(&st->tlist[in->b_temp],
                                                st->max_temp));
            int badorg = 0;
            if (aok && bok) {
                for (int ai = 0; ai < st->tlist[in->a_temp].n_alt; ai++) {
                    int aid = st->tlist[in->a_temp].ids[ai];
                    if (!st->lvalid[aid] ||
                        (st->lorig[aid] & BND_ORIG_UNKNOWN)) badorg = 1;
                }
                for (int bi = 0; bi < st->tlist[in->b_temp].n_alt; bi++) {
                    int bid = st->tlist[in->b_temp].ids[bi];
                    if (!st->lvalid[bid] ||
                        (st->lorig[bid] & BND_ORIG_UNKNOWN)) badorg = 1;
                }
            }
            if (!aok || !bok || badorg) {
                if (strict) {
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: List of Text equality with unknown provenance",
                        fn->name, in->line);
                    break;
                }
            }
            continue;
        }
        if (in->op == IR_TEXT_CHAR_CODE || in->op == IR_TEXT_READ ||
            in->op == IR_TEXT_GATHER) {
            if (!strict) continue;
            int borrow = 0;
            if (in->op == IR_TEXT_GATHER) {
                for (int a = 0; a < in->n_args; a++) {
                    BndTState *as = bnd_state_temp(st, in->arg_temps[a]);
                    if (bnd_tstate_known(as) &&
                        bnd_has_param_origin(as->origins))
                        borrow = 1;
                }
            } else {
                BndTState *src = bnd_state_temp(st, in->a_temp);
                if (bnd_tstate_known(src) &&
                    bnd_has_param_origin(src->origins))
                    borrow = 1;
            }
            if (borrow)
                ok = bnd_fail(ctx, "text-borrow-invalid",
                    "function '%s' line %d: operation is not allowed on a borrowed Text parameter",
                    fn->name, in->line);
            else
                ok = bnd_fail(ctx, "bounded-unsupported",
                    "function '%s' line %d: operation is not supported in the bounded slice",
                    fn->name, in->line);
            break;
        }
        if (in->op == IR_CALL) {
            int ci = bnd_fn_index(m, in->target);
            if (ci < 0) {
                if (!strict) continue;
                int has_text = bnd_is_text_type(in->dest_type);
                for (int a = 0; a < in->n_args && !has_text; a++) {
                    if (bnd_is_text_type(
                            bnd_cfg_temp_type(c, in->arg_temps[a])))
                        has_text = 1;
                }
                ok = bnd_fail(ctx, has_text ? "text-summary-unknown"
                                            : "bounded-unsupported",
                    "function '%s' line %d: bounded call to unknown function '%s'",
                    fn->name, in->line, in->target ? in->target : "?");
                break;
            }
            const IrFunction *cal = &m->functions[ci];
            int arg_unknown = 0;
            for (int p = 0; p < cal->n_params; p++) {
                if (!bnd_is_text_type(cal->params[p].type)) continue;
                int at = p < in->n_args ? in->arg_temps[p] : -1;
                BndTState *ast = bnd_state_temp(st, at);
                if (!bnd_tstate_known(ast)) {
                    if (strict) {
                        ok = bnd_fail(ctx, "unknown-storage",
                            "function '%s' line %d: passing Text with unknown provenance to '%s'",
                            fn->name, in->line,
                            in->target ? in->target : "?");
                        break;
                    }
                    arg_unknown = 1;
                }
            }
            if (!ok) break;
            if (bnd_is_text_type(cal->ret_type)) {
                if (arg_unknown) {
                    if (in->dest >= 0) bnd_state_temp_clear(st, in->dest);
                    continue;
                }
                BndSummary sm = sums[ci];
                unsigned long long res = 0;
                int prov_unknown = 0;
                if (sm.state != BND_SUM_VERIFIED || sm.origins == 0) {
                    if (strict) {
                        ok = bnd_fail(ctx, "text-summary-unknown",
                            "function '%s' line %d: call to '%s' has no verified Text return summary",
                            fn->name, in->line,
                            in->target ? in->target : "?");
                        break;
                    }
                    prov_unknown = 1;
                } else {
                    if (sm.origins & (1ULL << BND_O_STATIC))
                        res |= 1ULL << BND_O_STATIC;
                    for (int p = 0; p < cal->n_params &&
                                    p < BND_ORIG_MAX_PARAMS; p++) {
                        unsigned long long bit =
                            1ULL << (BND_O_PARAM_BASE + p);
                        if (!(sm.origins & bit)) continue;
                        int at = p < in->n_args ? in->arg_temps[p] : -1;
                        BndTState *ast = bnd_state_temp(st, at);
                        if (!bnd_tstate_known(ast)) {
                            prov_unknown = 1;
                            if (strict) {
                                ok = bnd_fail(ctx, "unknown-storage",
                                    "function '%s' line %d: Text return origin of '%s' has unknown argument provenance",
                                    fn->name, in->line,
                                    in->target ? in->target : "?");
                                break;
                            }
                        } else {
                            res |= ast->origins;
                        }
                    }
                }
                if (!ok) break;
                if (prov_unknown || res == 0 ||
                    (res & BND_ORIG_UNKNOWN)) {
                    if (in->dest >= 0) bnd_state_temp_clear(st, in->dest);
                } else if (in->dest >= 0) {
                    bnd_state_temp_set(st, in->dest, res,
                                       BND_DESC_FRAME, BND_SCOPE_ORD);
                }
            }
            continue;
        }
        if (in->op == IR_RET && bnd_is_text_type(fn->ret_type)) {
            if (in->a_temp < 0) {
                if (strict) {
                    ok = bnd_fail(ctx, "text-return-local",
                        "function '%s' line %d: Text-returning function has no return value",
                        fn->name, in->line);
                    break;
                }
                continue;
            }
            BndTState *rs = bnd_state_temp(st, in->a_temp);
            if (!bnd_tstate_known(rs)) {
                if (!strict) continue;
                ok = bnd_fail(ctx, "unknown-storage",
                    "function '%s' line %d: returning Text with unknown provenance",
                    fn->name, in->line);
                break;
            }
            if ((rs->origins & (1ULL << BND_O_LOCAL)) ||
                rs->scope == BND_SCOPE_ITER) {
                ok = bnd_fail(ctx, "text-return-local",
                    "function '%s' line %d: returning callee-local or iteration Text storage is forbidden",
                    fn->name, in->line);
                break;
            }
            if (collect && ret_accum) {
                *ret_accum |= rs->origins &
                    ~((1ULL << BND_O_LOCAL) | BND_ORIG_UNKNOWN);
            }
            continue;
        }
    }
    return ok;
}

static int bnd_cfg_run(const IrModule *m, const IrFunction *fn, BndCfg *c,
                       const BndSummary *sums, int collect,
                       unsigned long long *ret_out, BndCtx *ctx) {
    (void)m;
    int nb = fn->n_blocks;
    if (nb <= 0) return 1;
    BndState *in = (BndState *)calloc((size_t)nb, sizeof(BndState));
    BndState *initial = (BndState *)calloc((size_t)nb, sizeof(BndState));
    unsigned char *reach = (unsigned char *)calloc((size_t)nb, 1);
    if (!in || !initial || !reach) {
        free(in); free(initial); free(reach);
        return bnd_fail(ctx, "verification-oom",
            "function '%s': out of memory during Text lifetime analysis",
            fn->name);
    }
    int oom = 0;
    for (int bi = 0; bi < nb && !oom; bi++) {
        if (!bnd_state_alloc(&in[bi], c->max_temp, c->slots.n)) oom = 1;
        if (!oom &&
            !bnd_state_alloc(&initial[bi], c->max_temp, c->slots.n)) oom = 1;
    }
    if (oom) {
        for (int bi = 0; bi < nb; bi++) {
            bnd_state_free(&in[bi]);
            bnd_state_free(&initial[bi]);
        }
        free(in); free(initial); free(reach);
        return bnd_fail(ctx, "verification-oom",
            "function '%s': out of memory during Text lifetime analysis",
            fn->name);
    }
    int entry = c->entry_bi;
    if (entry < 0 || entry >= nb) entry = 0;
    for (int p = 0; p < fn->n_params; p++) {
        if (!bnd_is_text_type(fn->params[p].type)) continue;
        if (p >= BND_ORIG_MAX_PARAMS) continue;
        int si = bnd_slot_names_index(&c->slots, fn->params[p].name);
        if (si < 0) continue;
        in[entry].sa[si] = 1;
        in[entry].sm[si] = 0;
        in[entry].ss[si].origins = 1ULL << (BND_O_PARAM_BASE + p);
        in[entry].ss[si].desc = BND_DESC_CALLER;
        in[entry].ss[si].scope = BND_SCOPE_ORD;
    }
    reach[entry] = 1;
    if (!bnd_state_copy(&initial[entry], &in[entry])) {
        for (int bi = 0; bi < nb; bi++) {
            bnd_state_free(&in[bi]);
            bnd_state_free(&initial[bi]);
        }
        free(in); free(initial); free(reach);
        return bnd_fail(ctx, "verification-oom",
            "function '%s': out of memory during Text lifetime analysis",
            fn->name);
    }
    int changed = 1;
    int iters = 0;
    int maxit = nb * 8 + 32;
    int ok = 1;
    while (changed && iters < maxit && ok) {
        changed = 0;
        iters++;
        for (int bi = 0; bi < nb && ok; bi++) {
            if (!reach[bi]) continue;
            BndState cur;
            memset(&cur, 0, sizeof(cur));
            c->cur_bi = bi;
            if (!bnd_state_copy(&cur, &in[bi])) {
                bnd_state_free(&cur);
                ok = bnd_fail(ctx, "verification-oom",
                    "function '%s': out of memory during Text lifetime analysis",
                    fn->name);
                break;
            }
            ok = bnd_cfg_transfer(c, sums, &fn->blocks[bi], &cur,
                                  ret_out, collect, 0, ctx);
            if (!ok) {
                bnd_state_free(&cur);
                break;
            }
            int succ[2];
            int nsucc = 0;
            const IrBlock *blk = &fn->blocks[bi];
            if (blk->n_instrs > 0) {
                const IrInstr *last = &blk->instrs[blk->n_instrs - 1];
                if (last->op == IR_BR) {
                    int t = bnd_block_index(fn, last->target);
                    if (t >= 0) succ[nsucc++] = t;
                } else if (last->op == IR_BR_COND) {
                    int t = bnd_block_index(fn, last->target);
                    int t2 = bnd_block_index(fn, last->target2);
                    if (t >= 0) succ[nsucc++] = t;
                    if (t2 >= 0 && nsucc < 2) succ[nsucc++] = t2;
                }
            }
            for (int s2 = 0; s2 < nsucc && ok; s2++) {
                int t = succ[s2];
                if (!reach[t]) {
                    if (!bnd_state_copy(&in[t], &cur) ||
                        !bnd_state_copy(&initial[t], &cur)) {
                        ok = bnd_fail(ctx, "verification-oom",
                            "function '%s': out of memory during Text lifetime analysis",
                            fn->name);
                        break;
                    }
                    reach[t] = 1;
                    changed = 1;
                } else {
                    int is_loop =
                        c->loop_header[t] || c->loop_related[t];
                    int jch = 0;
                    if (!bnd_join_state(fn, &c->slots, &in[t], &cur,
                                        &initial[t], is_loop,
                                        fn->blocks[t].label, ctx, &jch)) {
                        ok = 0;
                        break;
                    }
                    if (jch) changed = 1;
                }
            }
            bnd_state_free(&cur);
        }
    }
    if (ok && changed && iters >= maxit) {
        ok = bnd_fail(ctx, "text-lifetime-conflict",
            "function '%s': Text lifetime analysis did not converge after %d iterations",
            fn->name, maxit);
    }
    if (ok && !collect) {
        for (int bi = 0; bi < nb && ok; bi++) {
            if (!reach[bi]) continue;
            BndState cur;
            memset(&cur, 0, sizeof(cur));
            c->cur_bi = bi;
            if (!bnd_state_copy(&cur, &in[bi])) {
                bnd_state_free(&cur);
                ok = bnd_fail(ctx, "verification-oom",
                    "function '%s': out of memory during Text lifetime analysis",
                    fn->name);
                break;
            }
            ok = bnd_cfg_transfer(c, sums, &fn->blocks[bi], &cur,
                                  NULL, 0, 1, ctx);
            bnd_state_free(&cur);
        }
    }
    for (int bi = 0; bi < nb; bi++) {
        bnd_state_free(&in[bi]);
        bnd_state_free(&initial[bi]);
    }
    free(in);
    free(initial);
    free(reach);
    return ok;
}

static int bnd_fn_uses_text(const IrFunction *fn) {
    if (bnd_is_text_type(fn->ret_type)) return 1;
    for (int p = 0; p < fn->n_params; p++)
        if (bnd_is_text_type(fn->params[p].type)) return 1;
    for (int bi = 0; bi < fn->n_blocks; bi++) {
        const IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++) {
            const IrInstr *in = &blk->instrs[k];
            switch (in->op) {
                case IR_CONST_TEXT:
                case IR_TEXT_AT:
                case IR_TEXT_GATHER:
                case IR_TEXT_READ:
                case IR_TEXT_JOIN:
                case IR_TEXT_OF:
                case IR_TEXT_BYTE_LEN:
                case IR_TEXT_CHAR_AT_BYTE:
                case IR_TEXT_ADVANCE:
                case IR_TEXT_CHAR_CODE:
                    return 1;
                default:
                    break;
            }
            if (bnd_is_text_type(in->a_type) ||
                bnd_is_text_type(in->b_type) ||
                bnd_is_text_type(in->dest_type) ||
                bnd_is_text_list(in->a_type) ||
                bnd_is_text_list(in->b_type) ||
                bnd_is_text_list(in->dest_type) ||
                bnd_is_scalar_map(in->a_type) ||
                bnd_is_scalar_map(in->b_type) ||
                bnd_is_scalar_map(in->dest_type) ||
                bnd_is_scalar_set(in->a_type) ||
                bnd_is_scalar_set(in->b_type) ||
                bnd_is_scalar_set(in->dest_type))
                return 1;
        }
    }
    return 0;
}

static int bnd_verify_fn(const IrModule *m, const IrFunction *fn, BndCtx *ctx) {
    BndFn b;
    memset(&b, 0, sizeof(b));
    if (ctx) {
        ctx->cur_fn = fn->name;
        ctx->cur_line = 0;
        ctx->cur_op = NULL;
        ctx->cur_var[0] = '\0';
    }
    b.m = m;
    b.fn = fn;
    b.stack_limit = m->bounded_stack_limit > 0 ? m->bounded_stack_limit
                                              : 1048576LL;
    for (int p = 0; p < fn->n_params; p++) {
        if (suru_type_is_reference(fn->params[p].type) &&
            !bnd_is_text_type(fn->params[p].type))
            return bnd_fail(ctx, "bounded-unsupported",
                "function '%s': reference parameter '%s' is not supported in the bounded slice",
                fn->name, fn->params[p].name);
        if (bnd_is_text_type(fn->params[p].type) &&
            p >= (int)BND_ORIG_MAX_PARAMS)
            return bnd_fail(ctx, "bounded-unsupported",
                "function '%s': too many Text parameters for bounded analysis",
                fn->name);
    }
    if (suru_type_is_reference(fn->ret_type) &&
        !bnd_is_text_type(fn->ret_type))
        return bnd_fail(ctx, "storage-escape",
            "function '%s': returning non-Text reference/stack storage is forbidden in the bounded slice",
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
        b.bnew = (unsigned char *)calloc((size_t)max_temp + 1, 1);
        if (!b.ttypes || !b.btemp || !b.bnew) {
            free(b.ttypes);
            free(b.btemp);
            free(b.bnew);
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
            bnd_ctx_site(ctx, fn, in);
            if (in->op == IR_LIST_MAKE) {
                if (bnd_is_text_list(in->dest_type)) {
                    for (int a = 0; a < in->n_args; a++) {
                        int t = in->arg_temps[a];
                        if (t < 0 || t > max_temp ||
                            !bnd_is_text_type(b.ttypes[t])) {
                            ok = bnd_fail(ctx, "bounded-unsupported",
                                "function '%s' line %d: bounded List of Text elements must be Text",
                                fn->name, in->line);
                            break;
                        }
                    }
                    if (!ok) break;
                    int cap = in->n_args > 8 ? in->n_args : 8;
                    if (cap > 1048576) {
                        ok = bnd_fail(ctx, "invalid-capacity",
                            "function '%s' line %d: invalid bounded List of Text capacity %d",
                            fn->name, in->line, cap);
                        break;
                    }
                    long long bytes = 16LL + (long long)cap * 40LL;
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
                    if (in->dest >= 0 && in->dest <= max_temp) {
                        b.btemp[in->dest] = 1;
                        b.bnew[in->dest] = 1;
                    }
                    continue;
                }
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
            } else if (in->op == IR_MAP_MAKE) {
                if (!bnd_is_scalar_map(in->dest_type)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: only bounded Map of Int to Int/Bool is supported",
                        fn->name, in->line);
                    break;
                }
                if (in->n_args % 2 != 0) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded map literal requires key/value pairs",
                        fn->name, in->line);
                    break;
                }
                SuruType kt = suru_type_key(in->dest_type);
                SuruType vt = suru_type_value(in->dest_type);
                for (int a = 0; a < in->n_args && ok; a += 2) {
                    int kt_t = in->arg_temps[a];
                    int vt_t = in->arg_temps[a + 1];
                    if (kt_t < 0 || kt_t > max_temp || b.ttypes[kt_t] != kt ||
                        vt_t < 0 || vt_t > max_temp || b.ttypes[vt_t] != vt) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded map entries must match Int key and value type",
                            fn->name, in->line);
                        break;
                    }
                }
                if (!ok) break;
                int entries = in->n_args / 2;
                int cap = entries > 8 ? entries : 8;
                if (cap > 1048576) {
                    ok = bnd_fail(ctx, "invalid-capacity",
                        "function '%s' line %d: invalid bounded map capacity %d",
                        fn->name, in->line, cap);
                    break;
                }
                long long bytes = 16LL + (long long)cap * 16LL;
                if (!bnd_frame_add(&b, ctx, fn, bytes, in->line)) {
                    ok = 0;
                    break;
                }
                if (in->dest >= 0 && in->dest <= max_temp) {
                    b.btemp[in->dest] = 1;
                    b.bnew[in->dest] = 1;
                }
            } else if (in->op == IR_SET_MAKE) {
                if (!bnd_is_scalar_set(in->dest_type)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: only bounded Set of Int/Bool is supported",
                        fn->name, in->line);
                    break;
                }
                SuruType et = suru_type_element(in->dest_type);
                for (int a = 0; a < in->n_args && ok; a++) {
                    int t = in->arg_temps[a];
                    if (t < 0 || t > max_temp || b.ttypes[t] != et) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded set elements must match Int/Bool element type",
                            fn->name, in->line);
                        break;
                    }
                }
                if (!ok) break;
                int cap = in->n_args > 8 ? in->n_args : 8;
                if (cap > 1048576) {
                    ok = bnd_fail(ctx, "invalid-capacity",
                        "function '%s' line %d: invalid bounded set capacity %d",
                        fn->name, in->line, cap);
                    break;
                }
                long long bytes = 16LL + (long long)cap * 8LL;
                if (!bnd_frame_add(&b, ctx, fn, bytes, in->line)) {
                    ok = 0;
                    break;
                }
                if (in->dest >= 0 && in->dest <= max_temp) {
                    b.btemp[in->dest] = 1;
                    b.bnew[in->dest] = 1;
                }
            } else if (in->op == IR_SET_UNION ||
                       in->op == IR_SET_INTERSECTION ||
                       in->op == IR_SET_DIFFERENCE) {
                if (!bnd_is_scalar_set(in->a_type) ||
                    in->a_type != in->b_type ||
                    in->a_type != in->dest_type) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded Set algebra requires matching bounded Set operands",
                        fn->name, in->line);
                    break;
                }
                long long ca = bnd_coll_temp_cap(fn, in->a_temp, 0, NULL);
                long long cb = bnd_coll_temp_cap(fn, in->b_temp, 0, NULL);
                long long out_cap = -1;
                if (ca == -2 || cb == -2) {
                    ok = bnd_fail(ctx, "invalid-capacity",
                        "function '%s' line %d: invalid bounded Set algebra capacity",
                        fn->name, in->line);
                    break;
                }
                if (ca < 0 || cb < 0) {
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: bounded Set algebra capacity cannot be established",
                        fn->name, in->line);
                    break;
                }
                if (in->op == IR_SET_UNION) {
                    if (ca > 1048576 - cb) {
                        ok = bnd_fail(ctx, "invalid-capacity",
                            "function '%s' line %d: bounded Set union capacity overflow",
                            fn->name, in->line);
                        break;
                    }
                    out_cap = ca + cb;
                } else if (in->op == IR_SET_INTERSECTION) {
                    out_cap = ca < cb ? ca : cb;
                } else {
                    out_cap = ca;
                }
                if (out_cap < 0 || out_cap > 1048576) {
                    ok = bnd_fail(ctx, "invalid-capacity",
                        "function '%s' line %d: invalid bounded Set algebra capacity",
                        fn->name, in->line);
                    break;
                }
                long long bytes = 16LL + out_cap * 8LL;
                if (!bnd_frame_add(&b, ctx, fn, bytes, in->line)) {
                    ok = 0;
                    break;
                }
                if (in->dest >= 0 && in->dest <= max_temp) {
                    b.btemp[in->dest] = 1;
                    b.bnew[in->dest] = 1;
                }
            } else if (in->op == IR_SET_SORTED) {
                if (!bnd_is_scalar_set(in->a_type) ||
                    !suru_type_is_list(in->dest_type) ||
                    suru_type_element(in->dest_type) !=
                        suru_type_element(in->a_type)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded set sorted requires bounded Set of Int/Bool",
                        fn->name, in->line);
                    break;
                }
                long long cap = bnd_coll_temp_cap(fn, in->a_temp, 0, NULL);
                if (cap == -2) {
                    ok = bnd_fail(ctx, "invalid-capacity",
                        "function '%s' line %d: invalid bounded set sorted capacity",
                        fn->name, in->line);
                    break;
                }
                if (cap < 0) {
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: bounded set sorted capacity cannot be established",
                        fn->name, in->line);
                    break;
                }
                if (cap > 1048576) {
                    ok = bnd_fail(ctx, "invalid-capacity",
                        "function '%s' line %d: invalid bounded set sorted capacity",
                        fn->name, in->line);
                    break;
                }
                long long bytes = 16LL + cap * 8LL;
                if (!bnd_frame_add(&b, ctx, fn, bytes, in->line)) {
                    ok = 0;
                    break;
                }
                if (in->dest >= 0 && in->dest <= max_temp) {
                    b.btemp[in->dest] = 1;
                    b.bnew[in->dest] = 1;
                }
            } else if (in->op == IR_MAP_SORTED_KEYS) {
                if (!bnd_is_scalar_map(in->a_type) ||
                    !suru_type_is_list(in->dest_type) ||
                    suru_type_element(in->dest_type) != TYPE_INT) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded map sorted_keys requires bounded Map of Int to Int/Bool",
                        fn->name, in->line);
                    break;
                }
                long long cap = bnd_coll_temp_cap(fn, in->a_temp, 0, NULL);
                if (cap == -2) {
                    ok = bnd_fail(ctx, "invalid-capacity",
                        "function '%s' line %d: invalid bounded map sorted_keys capacity",
                        fn->name, in->line);
                    break;
                }
                if (cap < 0) {
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: bounded map sorted_keys capacity cannot be established",
                        fn->name, in->line);
                    break;
                }
                if (cap > 1048576) {
                    ok = bnd_fail(ctx, "invalid-capacity",
                        "function '%s' line %d: invalid bounded map sorted_keys capacity",
                        fn->name, in->line);
                    break;
                }
                long long bytes = 16LL + cap * 8LL;
                if (!bnd_frame_add(&b, ctx, fn, bytes, in->line)) {
                    ok = 0;
                    break;
                }
                if (in->dest >= 0 && in->dest <= max_temp) {
                    b.btemp[in->dest] = 1;
                    b.bnew[in->dest] = 1;
                }
            } else if (in->op == IR_STORE && in->a_temp >= 0 &&
                       (bnd_temp_bounded(&b, in->a_temp) ||
                        (in->a_temp <= max_temp && b.ttypes &&
                         (bnd_is_scalar_map(b.ttypes[in->a_temp]) ||
                          bnd_is_scalar_set(b.ttypes[in->a_temp]) ||
                          bnd_is_text_list(b.ttypes[in->a_temp]))))) {
                if (!bnd_is_bounded_slot_name(fn, in->target, m->n_globals > 0)) {
                    ok = bnd_fail(ctx, "storage-escape",
                        "function '%s' line %d: bounded list escapes local frame via '%s'",
                        fn->name, in->line, in->target ? in->target : "?");
                    break;
                }
                int is_snap = in->target &&
                    strncmp(in->target, "$each_snapshot", 14) == 0;
                int ckind = bnd_is_text_list(in->a_type) ||
                            (in->a_temp >= 0 && in->a_temp <= max_temp &&
                             b.ttypes && bnd_is_text_list(b.ttypes[in->a_temp]));
                int mkind = bnd_is_scalar_map(in->a_type) ||
                            bnd_is_scalar_set(in->a_type) ||
                            (in->a_temp >= 0 && in->a_temp <= max_temp &&
                             b.ttypes &&
                             (bnd_is_scalar_map(b.ttypes[in->a_temp]) ||
                              bnd_is_scalar_set(b.ttypes[in->a_temp])));
                if ((ckind || mkind) &&
                    !b.bnew[in->a_temp] && !is_snap) {
                    ok = bnd_fail(ctx, "storage-escape",
                        "function '%s' line %d: bounded collection copy/alias is not supported",
                        fn->name, in->line);
                    break;
                }
                if (bnd_name_in(b.bslots, b.n_bslots, in->target)) {
                    if (!(ckind || mkind)) {
                        ok = bnd_fail(ctx, "storage-escape",
                            "function '%s' line %d: bounded list assignment/copy is not supported",
                            fn->name, in->line);
                        break;
                    }
                }
                if (!bnd_add_name(&b.bslots, &b.n_bslots, in->target)) {
                    ok = bnd_fail(ctx, "verification-oom",
                        "function '%s': allocation failed in bounded verifier", fn->name);
                    break;
                }
            } else if (in->op == IR_LOAD &&
                       (bnd_is_scalar_list(in->a_type) ||
                        bnd_is_text_list(in->a_type) ||
                        bnd_is_scalar_map(in->a_type) ||
                        bnd_is_scalar_map(in->dest_type) ||
                        bnd_is_scalar_set(in->a_type) ||
                        bnd_is_scalar_set(in->dest_type))) {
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
            bnd_ctx_site(ctx, fn, in);
            if (in->op == IR_LIST_MAKE) {
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                if (!ok) break;
                continue;
            }
            if (in->op == IR_MAP_MAKE || in->op == IR_SET_MAKE) {
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                if (!ok) break;
                continue;
            }
            if (in->op == IR_MAP_GET || in->op == IR_MAP_CONTAINS) {
                SuruType vt_get = suru_type_is_map(in->a_type)
                    ? suru_type_value(in->a_type) : TYPE_NONE;
                int d_ok = (in->op == IR_MAP_GET)
                    ? (in->dest_type == vt_get)
                    : (in->dest_type == TYPE_BOOL);
                if (!bnd_is_scalar_map(in->a_type) ||
                    in->b_type != TYPE_INT ||
                    !bnd_temp_bounded(&b, in->a_temp) ||
                    bnd_temp_bounded(&b, in->b_temp) || !d_ok) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded map lookup requires local bounded Map of Int to Int/Bool and matching key/result types",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 1);
                if (!ok) break;
                continue;
            }
            if (in->op == IR_MAP_KEY_AT) {
                if (!bnd_is_scalar_map(in->a_type) ||
                    in->b_type != TYPE_INT ||
                    in->dest_type != suru_type_key(in->a_type) ||
                    !bnd_temp_bounded(&b, in->a_temp) ||
                    bnd_temp_bounded(&b, in->b_temp)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded map key_at requires local bounded Map and Int index/key result",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 1);
                if (!ok) break;
                continue;
            }
            if (in->op == IR_MAP_INSERT || in->op == IR_MAP_REPLACE ||
                in->op == IR_MAP_REMOVE) {
                SuruType vt_m = suru_type_is_map(in->a_type)
                    ? suru_type_value(in->a_type) : TYPE_NONE;
                int b_ok = (in->op == IR_MAP_REMOVE)
                    ? 1
                    : (in->b_temp >= 0 && in->b_temp <= max_temp &&
                       b.ttypes[in->b_temp] == vt_m);
                if (!bnd_is_scalar_map(in->a_type) ||
                    !bnd_name_in(b.bslots, b.n_bslots, in->target) ||
                    in->a_temp < 0 || in->a_temp > max_temp ||
                    b.ttypes[in->a_temp] != TYPE_INT ||
                    bnd_temp_bounded(&b, in->a_temp) || !b_ok ||
                    (in->op != IR_MAP_REMOVE &&
                     (in->b_temp < 0 || in->b_temp > max_temp ||
                      bnd_temp_bounded(&b, in->b_temp)))) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded map mutation requires local bounded Map and matching key/value types",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                if (!ok) break;
                continue;
            }
            if (in->op == IR_SET_CONTAINS) {
                if (!bnd_is_scalar_set(in->a_type) ||
                    in->b_type != suru_type_element(in->a_type) ||
                    in->dest_type != TYPE_BOOL ||
                    !bnd_temp_bounded(&b, in->a_temp) ||
                    bnd_temp_bounded(&b, in->b_temp)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded set contains requires local bounded Set and matching element/result types",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 1);
                if (!ok) break;
                continue;
            }
            if (in->op == IR_SET_AT) {
                if (!bnd_is_scalar_set(in->a_type) ||
                    in->b_type != TYPE_INT ||
                    in->dest_type != suru_type_element(in->a_type) ||
                    !bnd_temp_bounded(&b, in->a_temp) ||
                    bnd_temp_bounded(&b, in->b_temp)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded set at requires local bounded Set and matching index/element types",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 1);
                if (!ok) break;
                continue;
            }
            if (in->op == IR_SET_ADD || in->op == IR_SET_DISCARD) {
                SuruType et_s = suru_type_is_set(in->a_type)
                    ? suru_type_element(in->a_type) : TYPE_NONE;
                if (!bnd_is_scalar_set(in->a_type) ||
                    !bnd_name_in(b.bslots, b.n_bslots, in->target) ||
                    in->a_temp < 0 || in->a_temp > max_temp ||
                    b.ttypes[in->a_temp] != et_s ||
                    bnd_temp_bounded(&b, in->a_temp)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded set mutation requires local bounded Set and matching element type",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                if (!ok) break;
                continue;
            }
            if (in->op == IR_SET_UNION || in->op == IR_SET_INTERSECTION ||
                in->op == IR_SET_DIFFERENCE) {
                if (!bnd_is_scalar_set(in->a_type) ||
                    in->a_type != in->b_type ||
                    in->a_type != in->dest_type ||
                    !bnd_temp_bounded(&b, in->a_temp) ||
                    !bnd_temp_bounded(&b, in->b_temp)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded Set algebra requires local bounded Set operands",
                        fn->name, in->line);
                    break;
                }
                continue;
            }
            if (in->op == IR_SET_SORTED) {
                if (!bnd_is_scalar_set(in->a_type) ||
                    !suru_type_is_list(in->dest_type) ||
                    suru_type_element(in->dest_type) !=
                        suru_type_element(in->a_type) ||
                    !bnd_temp_bounded(&b, in->a_temp)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded sorted requires local bounded Set of Int/Bool",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 1);
                if (!ok) break;
                continue;
            }
            if (in->op == IR_MAP_SORTED_KEYS) {
                if (!bnd_is_scalar_map(in->a_type) ||
                    !suru_type_is_list(in->dest_type) ||
                    suru_type_element(in->dest_type) != TYPE_INT ||
                    !bnd_temp_bounded(&b, in->a_temp)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded map sorted_keys requires local bounded Map and Int-key List result",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 1);
                if (!ok) break;
                continue;
            }
            if (in->op == IR_LIST_LEN) {
                if (bnd_is_text_elem(in->a_type)) {
                    /* Text provenance/lifetime is checked by the CFG pass. */
                    continue;
                }
                if (bnd_is_text_list(in->a_type)) {
                    if (!bnd_temp_bounded(&b, in->a_temp) ||
                        in->dest_type != TYPE_INT) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded List of Text length requires local bounded List of Text",
                            fn->name, in->line);
                        break;
                    }
                    ok = bnd_check_no_bounded_operands(&b, in, ctx, 1);
                    if (!ok) break;
                    continue;
                }
                if (bnd_is_scalar_map(in->a_type) ||
                    bnd_is_scalar_set(in->a_type)) {
                    if (!bnd_temp_bounded(&b, in->a_temp) ||
                        in->dest_type != TYPE_INT) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded collection length requires local bounded Map/Set",
                            fn->name, in->line);
                        break;
                    }
                    ok = bnd_check_no_bounded_operands(&b, in, ctx, 1);
                    if (!ok) break;
                    continue;
                }
                if (!bnd_is_scalar_list(in->a_type) ||
                    !bnd_temp_bounded(&b, in->a_temp)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded length requires local bounded List/Map/Set of Int/Bool",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 1);
                continue;
            }
            if (in->op == IR_LIST_AT) {
                if (bnd_is_text_list(in->a_type)) {
                    if (!bnd_temp_bounded(&b, in->a_temp) ||
                        bnd_temp_bounded(&b, in->b_temp) ||
                        in->b_type != TYPE_INT ||
                        in->dest_type != TYPE_TEXT) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded List of Text at requires local bounded List of Text and matching index/result types",
                            fn->name, in->line);
                        break;
                    }
                    if (!bnd_frame_add(&b, ctx, fn, 40, in->line)) {
                        ok = 0;
                        break;
                    }
                    ok = bnd_check_no_bounded_operands(&b, in, ctx, 1);
                    if (!ok) break;
                    continue;
                }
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
                if (bnd_is_text_list(in->a_type)) {
                    if (!bnd_name_in(b.bslots, b.n_bslots, in->target)) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: mutation requires local bounded List of Text",
                            fn->name, in->line);
                        break;
                    }
                    if (in->op == IR_LIST_APPEND &&
                        (in->a_temp < 0 || in->a_temp > max_temp ||
                         !bnd_is_text_type(b.ttypes[in->a_temp]))) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded List of Text append element type mismatch",
                            fn->name, in->line);
                        break;
                    }
                    if (in->op == IR_LIST_REPLACE &&
                        (in->a_temp < 0 || in->a_temp > max_temp ||
                         b.ttypes[in->a_temp] != TYPE_INT ||
                         in->b_temp < 0 || in->b_temp > max_temp ||
                         !bnd_is_text_type(b.ttypes[in->b_temp]))) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded List of Text replace index/value type mismatch",
                            fn->name, in->line);
                        break;
                    }
                    if (in->op == IR_LIST_REMOVE &&
                        (in->a_temp < 0 || in->a_temp > max_temp ||
                         b.ttypes[in->a_temp] != TYPE_INT)) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded List of Text remove index type mismatch",
                            fn->name, in->line);
                        break;
                    }
                    ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                    if (!ok) break;
                    continue;
                }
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
                    int is_text_param = 0;
                    for (int p = 0; p < fn->n_params; p++) {
                        if (fn->params[p].name && in->target &&
                            strcmp(fn->params[p].name, in->target) == 0 &&
                            bnd_is_text_type(fn->params[p].type))
                            is_text_param = 1;
                    }
                    if (is_text_param ||
                        bnd_is_bounded_slot_name(fn, in->target, 1) ||
                        (is_entry_fn && bnd_global_index(m, in->target) >= 0))
                        continue;
                }
                if ((!bnd_is_scalar_list(in->a_type) &&
                     !bnd_is_text_list(in->a_type) &&
                     !bnd_is_scalar_map(in->a_type) &&
                     !bnd_is_scalar_set(in->a_type)) ||
                    !bnd_name_in(b.bslots, b.n_bslots, in->target)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded cleanup requires local bounded List/Map/Set/Text",
                        fn->name, in->line);
                    break;
                }
                continue;
            }
            if (in->op == IR_LOAD) {
                if (in->a_type == TYPE_TEXT ||
                    suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    /* Text provenance/lifetime is checked by the CFG pass. */
                    continue;
                }
                if (bnd_is_scalar_list(in->a_type) ||
                    bnd_is_text_list(in->a_type) ||
                    bnd_is_scalar_map(in->a_type) ||
                    bnd_is_scalar_set(in->a_type)) {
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
                    /* Text provenance/lifetime is checked by the CFG pass. */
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
                continue;
            }
            if (in->op == IR_TEXT_AT) {
                if (in->dest_type != TYPE_TEXT) {
                    ok = bnd_fail(ctx, "unknown-storage",
                        "function '%s' line %d: bounded Text at requires Text result",
                        fn->name, in->line);
                    break;
                }
                if (!bnd_frame_add(&b, ctx, fn, 40, in->line)) { ok = 0; break; }
                continue;
            }
            if (in->op == IR_TEXT_BYTE_LEN) {
                continue;
            }
            if (in->op == IR_TEXT_CHAR_AT_BYTE) {
                if (!bnd_frame_add(&b, ctx, fn, 40, in->line)) { ok = 0; break; }
                continue;
            }
            if (in->op == IR_TEXT_ADVANCE) {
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
                continue;
            }
            if (in->op == IR_TEXT_OF) {
                if (suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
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
                continue;
            }
            if (in->op == IR_SHOW) {
                if (in->a_type == TYPE_TEXT ||
                    suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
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
                int cal_i = bnd_fn_index(m, in->target);
                if (cal_i < 0) {
                    int has_text = bnd_is_text_type(in->dest_type);
                    for (int a = 0; a < in->n_args && !has_text; a++) {
                        int at = in->arg_temps[a];
                        if (at >= 0 && at <= max_temp &&
                            bnd_is_text_type(b.ttypes[at]))
                            has_text = 1;
                    }
                    ok = bnd_fail(ctx, has_text ? "text-summary-unknown"
                                                : "bounded-unsupported",
                        "function '%s' line %d: bounded call to unknown function '%s'",
                        fn->name, in->line, in->target ? in->target : "?");
                    break;
                }
                const IrFunction *cal = &m->functions[cal_i];
                for (int p = 0; p < cal->n_params; p++) {
                    if (suru_type_is_reference(cal->params[p].type) &&
                        !bnd_is_text_type(cal->params[p].type)) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded calls require scalar or Text signatures",
                            fn->name, in->line);
                        break;
                    }
                }
                if (!ok) break;
                if (suru_type_is_reference(cal->ret_type) &&
                    !bnd_is_text_type(cal->ret_type)) {
                    ok = bnd_fail(ctx, "bounded-unsupported",
                        "function '%s' line %d: bounded calls require scalar or Text returns",
                        fn->name, in->line);
                    break;
                }
                for (int a = 0; a < in->n_args; a++) {
                    int at = in->arg_temps[a];
                    if (at >= 0 && at <= max_temp &&
                        suru_type_is_reference(b.ttypes[at]) &&
                        !bnd_is_text_type(b.ttypes[at])) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded call arguments must be scalar or Text",
                            fn->name, in->line);
                        break;
                    }
                }
                if (!ok) break;
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                if (!ok) break;
                if (bnd_is_text_type(cal->ret_type)) {
                    if (!bnd_frame_add(&b, ctx, fn, 40, in->line)) { ok = 0; break; }
                }
                continue;
            }
            if (in->op == IR_BINOP) {
                if (bnd_is_scalar_map(in->a_type) ||
                    bnd_is_scalar_set(in->a_type)) {
                    int aok = in->a_temp >= 0 && in->a_temp <= max_temp &&
                              bnd_temp_bounded(&b, in->a_temp) &&
                              b.ttypes[in->a_temp] == in->a_type;
                    int bok = in->b_temp >= 0 && in->b_temp <= max_temp &&
                              bnd_temp_bounded(&b, in->b_temp) &&
                              b.ttypes[in->b_temp] == in->b_type;
                    if ((in->binop != OP_IS &&
                         in->binop != OP_DIFFERS_FROM) ||
                        in->b_type != in->a_type ||
                        in->dest_type != TYPE_BOOL || !aok || !bok) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded Map/Set equality requires local bounded operands",
                            fn->name, in->line);
                        break;
                    }
                    continue;
                }
                if (bnd_is_text_list(in->a_type)) {
                    int aok = in->a_temp >= 0 && in->a_temp <= max_temp &&
                              bnd_temp_bounded(&b, in->a_temp) &&
                              bnd_is_text_list(b.ttypes[in->a_temp]);
                    int bok = in->b_temp >= 0 && in->b_temp <= max_temp &&
                              bnd_temp_bounded(&b, in->b_temp) &&
                              bnd_is_text_list(b.ttypes[in->b_temp]);
                    if ((in->binop != OP_IS &&
                         in->binop != OP_DIFFERS_FROM) ||
                        !aok || !bok || in->dest_type != TYPE_BOOL ||
                        !bnd_is_text_list(in->b_type)) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: bounded List of Text equality requires bounded List of Text operands",
                            fn->name, in->line);
                        break;
                    }
                    continue;
                }
                if (in->a_type == TYPE_TEXT ||
                    suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    if (in->binop != OP_IS && in->binop != OP_DIFFERS_FROM) {
                        ok = bnd_fail(ctx, "bounded-unsupported",
                            "function '%s' line %d: unsupported bounded Text binop",
                            fn->name, in->line);
                        break;
                    }
                    continue;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                continue;
            }
            if (in->op == IR_RET) {
                if (!bnd_is_text_type(fn->ret_type) &&
                    (bnd_is_text_type(in->a_type) ||
                     (suru_type_is_reference(fn->ret_type) &&
                      !bnd_is_text_type(fn->ret_type)))) {
                    ok = bnd_fail(ctx, "storage-escape",
                        "function '%s' line %d: returning Text/reference storage is forbidden",
                        fn->name, in->line);
                    break;
                }
                ok = bnd_check_no_bounded_operands(&b, in, ctx, 0);
                continue;
            }
            if (in->op == IR_TEXT_CHAR_CODE || in->op == IR_TEXT_GATHER ||
                in->op == IR_TEXT_READ) {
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
    free(b.bnew);
    free((void *)b.bslots);
    return ok;
}

int ir_bounded_verify_diag(const IrModule *m, char **class_out,
                           char **err_out, char **detail_out) {
    if (class_out) *class_out = NULL;
    if (err_out) *err_out = NULL;
    if (detail_out) *detail_out = NULL;
    if (!m) return 0;
    BndCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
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
                    bnd_ctx_site(&ctx, fn, in);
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
    int nfun = m->n_functions;
    unsigned char *uses_text = nfun > 0 ? (unsigned char *)calloc((size_t)nfun, 1) : NULL;
    BndSummary *sums = nfun > 0 ? (BndSummary *)calloc((size_t)nfun, sizeof(BndSummary)) : NULL;
    if (nfun > 0 && (!uses_text || !sums)) {
        free(uses_text); free(sums);
        bnd_fail(&ctx, "verification-oom",
            "bounded verifier allocation failed for Text summaries");
        goto failed;
    }
    for (int fi = 0; fi < nfun; fi++) {
        if (!bnd_verify_fn(m, &m->functions[fi], &ctx)) {
            free(uses_text); free(sums); goto failed;
        }
        uses_text[fi] = (unsigned char)bnd_fn_uses_text(&m->functions[fi]);
    }
    /* Summary fixpoint for Text-returning functions. */
    long long cap = 8;
    for (int fi = 0; fi < nfun; fi++) {
        const IrFunction *fn = &m->functions[fi];
        if (!bnd_is_text_type(fn->ret_type)) continue;
        cap += 1;
        for (int p = 0; p < fn->n_params; p++)
            if (bnd_is_text_type(fn->params[p].type)) cap += 1;
    }
    cap += nfun;
    int converged = 0;
    for (int iter = 0; iter < cap; iter++) {
        int sm_changed = 0;
        for (int fi = 0; fi < nfun; fi++) {
            const IrFunction *fn = &m->functions[fi];
            if (!bnd_is_text_type(fn->ret_type)) continue;
            BndCfg c;
            if (!bnd_cfg_build(m, fn, &c)) {
                bnd_cfg_free(&c);
                free(uses_text); free(sums);
                bnd_fail(&ctx, "verification-oom",
                    "function '%s': out of memory during Text summary analysis",
                    fn->name);
                goto failed;
            }
            unsigned long long bits = 0;
            int okc = bnd_cfg_run(m, fn, &c, sums, 1, &bits, &ctx);
            bnd_cfg_free(&c);
            if (!okc) { free(uses_text); free(sums); goto failed; }
            unsigned long long sym = bits &
                ~((1ULL << BND_O_LOCAL) | BND_ORIG_UNKNOWN);
            if (sym & ~sums[fi].origins) {
                sums[fi].origins |= sym;
                sm_changed = 1;
            }
            sums[fi].state = BND_SUM_VERIFIED;
        }
        if (!sm_changed) { converged = 1; break; }
    }
    if (!converged) {
        free(uses_text); free(sums);
        bnd_fail(&ctx, "text-recursive-summary-unknown",
            "bounded Text function summaries did not converge");
        goto failed;
    }
    for (int fi = 0; fi < nfun; fi++) {
        if (!bnd_is_text_type(m->functions[fi].ret_type)) continue;
        if (sums[fi].origins == 0) {
            free(uses_text); free(sums);
            bnd_fail(&ctx, "text-recursive-summary-unknown",
                "function '%s': Text return origins could not be established",
                m->functions[fi].name);
            goto failed;
        }
    }
    /* Final Text provenance/lifetime validation in module order. */
    for (int fi = 0; fi < nfun; fi++) {
        if (!uses_text[fi]) continue;
        const IrFunction *fn = &m->functions[fi];
        BndCfg c;
        if (!bnd_cfg_build(m, fn, &c)) {
            bnd_cfg_free(&c);
            free(uses_text); free(sums);
            bnd_fail(&ctx, "verification-oom",
                "function '%s': out of memory during Text lifetime analysis",
                fn->name);
            goto failed;
        }
        int okc = bnd_cfg_run(m, fn, &c, sums, 0, NULL, &ctx);
        bnd_cfg_free(&c);
        if (!okc) { free(uses_text); free(sums); goto failed; }
    }
    free(uses_text);
    free(sums);
    return 1;
failed:
    if (class_out) *class_out = ctx.cls ? bnd_strdup(ctx.cls) : NULL;
    if (err_out) {
        *err_out = ctx.msg ? ctx.msg : bnd_strdup("bounded verification failed");
        ctx.msg = NULL;
    }
    if (detail_out) {
        if (!ctx.detail) bnd_ctx_detail(&ctx);
        *detail_out = ctx.detail;
        ctx.detail = NULL;
    }
    free(ctx.msg);
    free(ctx.detail);
    return 0;
}

int ir_bounded_verify(const IrModule *m, char **class_out, char **err_out) {
    return ir_bounded_verify_diag(m, class_out, err_out, NULL);
}
