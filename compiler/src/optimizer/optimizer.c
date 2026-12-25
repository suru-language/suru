#include "suru/optimizer.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/*
 * Conservative optimization passes over SURU IR (docs/compiler/optimizer.md).
 *
 * Semantics contract (spec-0.2.md section 8): add/sub/mul wrap (defined);
 * div/rem TRAP on zero divisor and on Int64-min / -1 -- those are never
 * folded. Text equality folds by exact string equality.
 *
 * Implementation notes:
 *  - Temps are SSA: a temp is written by exactly one instruction (its dest),
 *    so constant propagation replaces uses of const temps with the constant.
 *  - store/load forwarding is block-local and stops at the next store to
 *    the same slot.
 *  - "Side-effecting" instructions are never removed: show, call, store,
 *    terminators (br/brc/ret/unreachable).
 */

static char *xdup(const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s) + 1;
    char *p = (char *)malloc(len);
    if (p) memcpy(p, s, len);
    return p;
}

static int temp_used(IrFunction *fn, int temp);

/* Insert a zeroed instruction immediately before a block terminator (or at
 * the end when the block has no terminator). Used to release a reference
 * temporary whose consumer was folded away. */
static IrInstr *opt_insert_before_term(IrBlock *blk) {
    int n = blk->n_instrs;
    int pos = n;
    if (n > 0) {
        IrOp last = blk->instrs[n - 1].op;
        if (last == IR_RET || last == IR_BR || last == IR_BR_COND ||
            last == IR_UNREACHABLE)
            pos = n - 1;
    }
    blk->instrs = (IrInstr *)realloc(blk->instrs,
        (size_t)(n + 1) * sizeof(IrInstr));
    if (!blk->instrs) return NULL;
    if (pos < n)
        memmove(&blk->instrs[pos + 1], &blk->instrs[pos],
                (size_t)(n - pos) * sizeof(IrInstr));
    memset(&blk->instrs[pos], 0, sizeof(IrInstr));
    blk->n_instrs = n + 1;
    return &blk->instrs[pos];
}

/* Release a reference temporary that became dead after folding its only
 * consumer. Storing into a hidden slot then collection.release keeps the
 * existing IR/backend ownership contract (there is no temp-release op). */
static void opt_release_dead_temp(IrFunction *fn, IrBlock *blk, int temp,
                                  SuruType ty) {
    (void)fn;
    if (temp < 0 || !suru_type_is_reference(ty)) return;
    if (temp_used(fn, temp)) return;
    char slot[64];
    snprintf(slot, sizeof(slot), "$own_drop$%d", temp);
    /* Ensure the temp is not released twice if the fold pass runs again. */
    for (int b = 0; b < fn->n_blocks; b++) {
        IrBlock *bb = &fn->blocks[b];
        for (int k = 0; k < bb->n_instrs; k++) {
            IrInstr *x = &bb->instrs[k];
            if (x->op == IR_COLLECTION_RELEASE && x->target &&
                strcmp(x->target, slot) == 0)
                return;
        }
    }
    IrInstr *st = opt_insert_before_term(blk);
    if (!st) return;
    st->op = IR_STORE;
    st->dest = -1;
    st->a_temp = temp;
    st->b_temp = -1;
    st->a_type = ty;
    st->target = xdup(slot);
    IrInstr *rel = opt_insert_before_term(blk);
    if (!rel) return;
    rel->op = IR_COLLECTION_RELEASE;
    rel->dest = -1;
    rel->a_temp = -1;
    rel->b_temp = -1;
    rel->a_type = ty;
    rel->target = xdup(slot);
}

/* ------------------------------------------------------------------ */
/*  Helpers                                                             */
/* ------------------------------------------------------------------ */
static IrInstr *find_def(IrFunction *fn, int temp) {
    if (temp < 0) return NULL;
    for (int b = 0; b < fn->n_blocks; b++) {
        IrBlock *blk = &fn->blocks[b];
        for (int k = 0; k < blk->n_instrs; k++) {
            if (blk->instrs[k].dest == temp) return &blk->instrs[k];
        }
    }
    return NULL;
}

static int block_index_by_label(const IrFunction *fn, const char *label) {
    for (int i = 0; i < fn->n_blocks; i++) {
        if (strcmp(fn->blocks[i].label, label) == 0) return i;
    }
    return -1;
}

/* Is the def instr a constant (const.i64/bool/text)? */
static int def_is_const(IrFunction *fn, int temp) {
    IrInstr *def = find_def(fn, temp);
    return def && (def->op == IR_CONST_I64 || def->op == IR_CONST_BOOL ||
                   def->op == IR_CONST_TEXT);
}

static int temp_used(IrFunction *fn, int temp) {
    for (int b = 0; b < fn->n_blocks; b++) {
        IrBlock *blk = &fn->blocks[b];
        for (int k = 0; k < blk->n_instrs; k++) {
            IrInstr *in = &blk->instrs[k];
            if (in->a_temp == temp || in->b_temp == temp) return 1;
            /* Any instruction carrying temp arguments (calls,
             * list construction) keeps them alive. */
            for (int a = 0; a < in->n_args; a++) {
                if (in->arg_temps[a] == temp) return 1;
            }
            /* ret with value */
            if (in->op == IR_RET && in->a_temp == temp) return 1;
        }
    }
    return 0;
}

static int instr_has_side_effects(const IrInstr *in) {
    switch (in->op) {
        case IR_SHOW: case IR_CALL: case IR_STORE:
        case IR_BR: case IR_BR_COND: case IR_RET: case IR_UNREACHABLE:
        /* Collections are kept conservatively: construction allocates,
         * access/mutation may raise defined runtime errors, and the
         * retain/release/detach pair must execute exactly once. */
        case IR_LIST_MAKE: case IR_LIST_AT: case IR_LIST_LEN:
        case IR_MAP_MAKE: case IR_MAP_GET: case IR_MAP_CONTAINS:
        case IR_LIST_APPEND: case IR_LIST_REPLACE: case IR_LIST_REMOVE:
        case IR_MAP_INSERT: case IR_MAP_REPLACE: case IR_MAP_REMOVE:
        case IR_SET_MAKE: case IR_SET_ADD: case IR_SET_DISCARD:
        case IR_SET_CONTAINS: case IR_SET_AT: case IR_MAP_KEY_AT:
        case IR_SET_UNION: case IR_SET_INTERSECTION: case IR_SET_DIFFERENCE:
        case IR_TEXT_JOIN: case IR_TEXT_OF:
        case IR_TEXT_AT: case IR_TEXT_GATHER: case IR_TEXT_READ:
        case IR_TEXT_BYTE_LEN: case IR_TEXT_CHAR_AT_BYTE: case IR_TEXT_ADVANCE:
        case IR_GLOBAL_LOAD: case IR_GLOBAL_INIT: case IR_GLOBAL_STORE:
        case IR_SET_SORTED: case IR_MAP_SORTED_KEYS:
        case IR_ARGS_COUNT: case IR_ARG: case IR_FAIL_WITH: case IR_FILE_EXISTS:
        case IR_TEXT_CHAR_CODE:
        case IR_COLLECTION_DETACH: case IR_COLLECTION_RELEASE:
            return 1;
        default:
            return 0;
    }
}

/* ------------------------------------------------------------------ */
/*  Pass 1: constant folding                                            */
/* ------------------------------------------------------------------ */
static int fold_wraps_add(long a, long b, long *out) {
    *out = (long)((unsigned long)a + (unsigned long)b);
    return 1;
}
static int fold_wraps_sub(long a, long b, long *out) {
    *out = (long)((unsigned long)a - (unsigned long)b);
    return 1;
}
static int fold_wraps_mul(long a, long b, long *out) {
    *out = (long)((unsigned long)a * (unsigned long)b);
    return 1;
}

static int fold_div(long a, long b, long *out) {
    if (b == 0) return 0;                          /* trap: never fold */
    if (a == -9223372036854775807L - 1 && b == -1) return 0; /* trap */
    *out = a / b;
    return 1;
}

static int fold_mod(long a, long b, long *out) {
    if (b == 0) return 0;
    if (a == -9223372036854775807L - 1 && b == -1) return 0;
    *out = a % b;
    return 1;
}

static int const_defs_equal(const IrInstr *x, const IrInstr *y) {
    if (x->op != y->op) return 0;
    switch (x->op) {
        case IR_CONST_I64:  return x->a_int == y->a_int;
        case IR_CONST_BOOL: return x->a_bool == y->a_bool;
        case IR_CONST_TEXT:
            return strcmp(x->a_text ? x->a_text : "",
                          y->a_text ? y->a_text : "") == 0;
        default: return 0;
    }
}

static int def_is_const_instr(const IrInstr *d) {
    return d && (d->op == IR_CONST_I64 || d->op == IR_CONST_BOOL ||
                 d->op == IR_CONST_TEXT);
}

static int fold_set_algebra(IrFunction *fn, IrBlock *blk, IrInstr *in) {
    if (in->op != IR_SET_UNION && in->op != IR_SET_INTERSECTION &&
        in->op != IR_SET_DIFFERENCE) return 0;
    int old_a = in->a_temp;
    int old_b = in->b_temp;
    SuruType old_aty = in->a_type;
    SuruType old_bty = in->b_type;
    IrInstr *da = find_def(fn, in->a_temp);
    IrInstr *db = find_def(fn, in->b_temp);
    if (!da || !db || da->op != IR_SET_MAKE || db->op != IR_SET_MAKE) return 0;
    for (int i = 0; i < da->n_args; i++)
        if (!def_is_const_instr(find_def(fn, da->arg_temps[i]))) return 0;
    for (int i = 0; i < db->n_args; i++)
        if (!def_is_const_instr(find_def(fn, db->arg_temps[i]))) return 0;

    int cap = da->n_args + db->n_args;
    int *result = cap ? (int *)calloc((size_t)cap, sizeof(int)) : NULL;
    int n = 0;

    for (int i = 0; i < da->n_args; i++) {
        int t = da->arg_temps[i];
        IrInstr *d = find_def(fn, t);
        int present_in_b = 0;
        for (int j = 0; j < db->n_args; j++) {
            if (const_defs_equal(d, find_def(fn, db->arg_temps[j]))) {
                present_in_b = 1;
                break;
            }
        }
        if (in->op == IR_SET_INTERSECTION && !present_in_b) continue;
        if (in->op == IR_SET_DIFFERENCE && present_in_b) continue;
        int duplicate = 0;
        for (int j = 0; j < n; j++)
            if (const_defs_equal(d, find_def(fn, result[j]))) duplicate = 1;
        if (!duplicate) result[n++] = t;
    }
    if (in->op == IR_SET_UNION) {
        for (int i = 0; i < db->n_args; i++) {
            int t = db->arg_temps[i];
            IrInstr *d = find_def(fn, t);
            int duplicate = 0;
            for (int j = 0; j < n; j++)
                if (const_defs_equal(d, find_def(fn, result[j]))) duplicate = 1;
            if (!duplicate) result[n++] = t;
        }
    }

    in->op = IR_SET_MAKE;
    in->a_type = suru_type_element(in->dest_type);
    in->b_type = TYPE_NONE;
    in->a_temp = -1;
    in->b_temp = -1;
    in->arg_temps = result;
    in->n_args = n;
    /* The original set operands are no longer consumed by this instruction;
     * release them if nothing else uses them. */
    opt_release_dead_temp(fn, blk, old_a, old_aty);
    opt_release_dead_temp(fn, blk, old_b, old_bty);
    return 1;
}

static int fold_length(IrFunction *fn, IrBlock *blk, IrInstr *in) {
    if (in->op != IR_LIST_LEN || in->dest < 0) return 0;
    IrInstr *d = find_def(fn, in->a_temp);
    if (!d) return 0;
    int old_temp = d->dest;
    SuruType old_ty = in->a_type;
    long n;
    if (d->op == IR_LIST_MAKE || d->op == IR_SET_MAKE) {
        int all_const = 1;
        for (int i = 0; i < d->n_args; i++)
            if (!def_is_const_instr(find_def(fn, d->arg_temps[i]))) all_const = 0;
        if (!all_const) return 0;
        n = d->n_args;
    } else if (d->op == IR_MAP_MAKE) {
        int all_const = 1;
        for (int i = 0; i + 1 < d->n_args; i += 2)
            if (!def_is_const_instr(find_def(fn, d->arg_temps[i])) ||
                !def_is_const_instr(find_def(fn, d->arg_temps[i + 1]))) all_const = 0;
        if (!all_const) return 0;
        n = d->n_args / 2;
    } else if (d->op == IR_CONST_TEXT &&
               suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
        const char *p = d->a_text ? d->a_text : "";
        n = 0;
        for (; *p; p++)
            if (((unsigned char)*p & 0xC0) != 0x80) n++;
    } else {
        return 0;
    }
    in->op = IR_CONST_I64;
    in->a_int = n;
    in->a_temp = -1;
    in->b_temp = -1;
    in->a_type = TYPE_INT;
    in->dest_type = TYPE_INT;
    opt_release_dead_temp(fn, blk, old_temp, old_ty);
    return 1;
}

static int pass_fold(IrFunction *fn) {
    int changed = 0;
    for (int b = 0; b < fn->n_blocks; b++) {
        IrBlock *blk = &fn->blocks[b];
        for (int k = 0; k < blk->n_instrs; k++) {
            IrInstr *in = &blk->instrs[k];
            if (fold_length(fn, blk, in) || fold_set_algebra(fn, blk, in)) {
                changed = 1;
                continue;
            }
            if (in->op != IR_BINOP && in->op != IR_UNOP) continue;
            if (in->dest < 0) continue;

            IrInstr *da = in->a_temp >= 0 ? find_def(fn, in->a_temp) : NULL;
            if (!da) continue;

            if (in->op == IR_UNOP) {
                if (da->op == IR_CONST_I64 && in->unop == OP_MINUS) {
                    in->op = IR_CONST_I64;
                    in->a_int = (long)(0UL - (unsigned long)da->a_int);
                    in->dest_type = TYPE_INT;
                    in->a_temp = -1;
                    changed = 1;
                } else if (da->op == IR_CONST_BOOL && in->unop == OP_NOT) {
                    in->op = IR_CONST_BOOL;
                    in->a_bool = da->a_bool ? 0 : 1;
                    in->dest_type = TYPE_BOOL;
                    in->a_temp = -1;
                    changed = 1;
                }
                continue;
            }

            /* binop: need both operands constant */
            IrInstr *db = in->b_temp >= 0 ? find_def(fn, in->b_temp) : NULL;
            if (!db) continue;

            if (in->binop == OP_PLUS || in->binop == OP_MINUS ||
                in->binop == OP_TIMES || in->binop == OP_DIVIDED_BY ||
                in->binop == OP_REMAINDER_OF) {
                if (da->op != IR_CONST_I64 || db->op != IR_CONST_I64) continue;
                long r;
                int folded = 0;
                switch (in->binop) {
                    case OP_PLUS:  folded = fold_wraps_add(da->a_int, db->a_int, &r); break;
                    case OP_MINUS: folded = fold_wraps_sub(da->a_int, db->a_int, &r); break;
                    case OP_TIMES: folded = fold_wraps_mul(da->a_int, db->a_int, &r); break;
                    case OP_DIVIDED_BY: folded = fold_div(da->a_int, db->a_int, &r); break;
                    case OP_REMAINDER_OF: folded = fold_mod(da->a_int, db->a_int, &r); break;
                    default: break;
                }
                if (!folded) continue;
                in->op = IR_CONST_I64;
                in->a_int = r;
                in->dest_type = TYPE_INT;
                in->a_temp = -1;
                in->b_temp = -1;
                changed = 1;
            } else if (in->binop == OP_ABOVE || in->binop == OP_BELOW ||
                       in->binop == OP_AT_LEAST || in->binop == OP_AT_MOST) {
                if (da->op != IR_CONST_I64 || db->op != IR_CONST_I64) continue;
                int r;
                switch (in->binop) {
                    case OP_ABOVE:    r = da->a_int >  db->a_int; break;
                    case OP_BELOW:    r = da->a_int <  db->a_int; break;
                    case OP_AT_LEAST: r = da->a_int >= db->a_int; break;
                    case OP_AT_MOST:  r = da->a_int <= db->a_int; break;
                    default: continue;
                }
                in->op = IR_CONST_BOOL;
                in->a_bool = r;
                in->dest_type = TYPE_BOOL;
                in->a_temp = -1;
                in->b_temp = -1;
                changed = 1;
            } else if (in->binop == OP_AND || in->binop == OP_OR) {
                if (da->op != IR_CONST_BOOL || db->op != IR_CONST_BOOL) continue;
                int r = (in->binop == OP_AND)
                    ? (da->a_bool && db->a_bool)
                    : (da->a_bool || db->a_bool);
                in->op = IR_CONST_BOOL;
                in->a_bool = r;
                in->dest_type = TYPE_BOOL;
                in->a_temp = -1;
                in->b_temp = -1;
                changed = 1;
            } else if (in->binop == OP_IS || in->binop == OP_DIFFERS_FROM) {
                int r;
                if (suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    continue; /* text values are runtime objects; no folding */
                } else if (suru_type_kind(in->a_type) == SURU_TYPE_BOOL) {
                    if (da->op != IR_CONST_BOOL || db->op != IR_CONST_BOOL) continue;
                    int eq = da->a_bool == db->a_bool;
                    r = (in->binop == OP_IS) ? eq : !eq;
                } else { /* Int */
                    if (da->op != IR_CONST_I64 || db->op != IR_CONST_I64) continue;
                    int eq = da->a_int == db->a_int;
                    r = (in->binop == OP_IS) ? eq : !eq;
                }
                in->op = IR_CONST_BOOL;
                in->a_bool = r;
                in->dest_type = TYPE_BOOL;
                in->a_temp = -1;
                in->b_temp = -1;
                changed = 1;
            }
        }
    }
    return changed;
}

/* ------------------------------------------------------------------ */
/*  Pass 2: local constant propagation (temps only, SSA)                */
/* ------------------------------------------------------------------ */
/* Only the A operand position can hold an inlined constant in the IR
 * (IrInstr has a_int/a_bool/a_text but no b_int), so we propagate into
 * A slots of binop/unop and into branch conditions. B operands keep
 * referencing the defining temp; folding handles constant pairs anyway. */
static int pass_propagate(IrFunction *fn) {
    int changed = 0;
    for (int b = 0; b < fn->n_blocks; b++) {
        IrBlock *blk = &fn->blocks[b];
        for (int k = 0; k < blk->n_instrs; k++) {
            IrInstr *in = &blk->instrs[k];
            if (in->a_temp < 0 || !def_is_const(fn, in->a_temp)) continue;
            if (!(in->op == IR_BINOP || in->op == IR_UNOP ||
                  in->op == IR_BR_COND)) {
                continue;
            }
            IrInstr *def = find_def(fn, in->a_temp);
            if (def->op == IR_CONST_I64) {
                in->a_int = def->a_int;
            } else if (def->op == IR_CONST_BOOL) {
                in->a_bool = def->a_bool;
            } else if (def->op == IR_CONST_TEXT) {
                in->a_text = def->a_text; /* borrowed from the const instr */
            }
            in->a_temp = -1;
            changed = 1;
        }
    }
    return changed;
}

/* ------------------------------------------------------------------ */
/*  Pass 3: dead code elimination (unused pure temps)                   */
/* ------------------------------------------------------------------ *//* ------------------------------------------------------------------ */
/*  Pass 3: dead code elimination (unused pure temps)                   */
/* ------------------------------------------------------------------ */
static int pass_dce(IrFunction *fn) {
    int changed = 0;
    for (int b = 0; b < fn->n_blocks; b++) {
        IrBlock *blk = &fn->blocks[b];
        for (int k = 0; k < blk->n_instrs; k++) {
            IrInstr *in = &blk->instrs[k];
            if (in->op == IR_COLLECTION_RELEASE && in->target) {
                /* Keep release instructions side-effecting. */
            }
            if (instr_has_side_effects(in)) continue;
            if (in->dest < 0) continue;
            if (in->op == IR_CONST_I64 || in->op == IR_CONST_BOOL ||
                in->op == IR_CONST_TEXT || in->op == IR_LOAD) {
                if (!temp_used(fn, in->dest)) {
                    /* remove by shifting */
                    memmove(&blk->instrs[k], &blk->instrs[k + 1],
                            (size_t)(blk->n_instrs - k - 1) * sizeof(IrInstr));
                    blk->n_instrs--;
                    changed = 1;
                    k--; /* re-examine this slot */
                }
            }
        }
    }
    return changed;
}

/* ------------------------------------------------------------------ */
/*  Pass 4: constant conditional branch simplification                  */
/* ------------------------------------------------------------------ */
static int pass_const_branch(IrFunction *fn) {
    int changed = 0;
    for (int b = 0; b < fn->n_blocks; b++) {
        IrBlock *blk = &fn->blocks[b];
        for (int k = 0; k < blk->n_instrs; k++) {
            IrInstr *in = &blk->instrs[k];
            if (in->op != IR_BR_COND) continue;
            /* The condition is either a defining temp or an inlined
             * constant placed by pass_propagate (a_temp == -1, a_bool set). */
            int known = 0;
            int value = 0;
            if (in->a_temp >= 0) {
                IrInstr *def = find_def(fn, in->a_temp);
                if (def && def->op == IR_CONST_BOOL) {
                    known = 1;
                    value = def->a_bool;
                }
            } else {
                known = 1;           /* propagated inline constant */
                value = in->a_bool;
            }
            if (!known) continue;
            const char *taken = value ? in->target : in->target2;
            char *copy = xdup(taken);   /* duplicate BEFORE freeing */
            free((char *)in->target);
            free((char *)in->target2);
            in->target = copy;
            in->target2 = NULL;
            in->op = IR_BR;
            in->a_temp = -1;
            changed = 1;
        }
    }
    return changed;
}

/* ------------------------------------------------------------------ */
/*  Pass 5: unreachable block removal                                   */
/* ------------------------------------------------------------------ */
static int pass_unreachable(IrFunction *fn) {
    /* compute referenced labels */
    int *referenced = (int *)calloc((size_t)fn->n_blocks, sizeof(int));
    for (int b = 0; b < fn->n_blocks; b++) {
        IrBlock *blk = &fn->blocks[b];
        for (int k = 0; k < blk->n_instrs; k++) {
            IrInstr *in = &blk->instrs[k];
            if (in->op == IR_BR && in->target) {
                int idx = block_index_by_label(fn, in->target);
                if (idx >= 0) referenced[idx] = 1;
            } else if (in->op == IR_BR_COND) {
                if (in->target) {
                    int idx = block_index_by_label(fn, in->target);
                    if (idx >= 0) referenced[idx] = 1;
                }
                if (in->target2) {
                    int idx = block_index_by_label(fn, in->target2);
                    if (idx >= 0) referenced[idx] = 1;
                }
            }
        }
    }
    /* entry is always reachable */
    for (int b = 0; b < fn->n_blocks; b++) {
        if (strcmp(fn->blocks[b].label, "entry") == 0) referenced[b] = 1;
    }

    int changed = 0;
    for (int b = fn->n_blocks - 1; b >= 0; b--) {
        if (!referenced[b]) {
            IrBlock *blk = &fn->blocks[b];
            for (int k = 0; k < blk->n_instrs; k++) {
                IrInstr *in = &blk->instrs[k];
                free((char *)in->target);
                free((char *)in->target2);
                free(in->arg_temps);
                if (in->op == IR_CONST_TEXT) free((char *)in->a_text);
            }
            free(blk->label);
            free(blk->instrs);
            memmove(&fn->blocks[b], &fn->blocks[b + 1],
                    (size_t)(fn->n_blocks - b - 1) * sizeof(IrBlock));
            fn->n_blocks--;
            changed = 1;
        }
    }
    free(referenced);
    return changed;
}

/* ------------------------------------------------------------------ */
/*  Driver                                                              */
/* ------------------------------------------------------------------ */
static void optimize_fn(IrFunction *fn, int level) {
    if (level < 1) return;
    for (;;) {
        int changed = 0;
        changed |= pass_fold(fn);
        pass_propagate(fn);          /* single sweep; fixpoint via outer loop */
        changed |= pass_dce(fn);
        changed |= pass_const_branch(fn);
        changed |= pass_unreachable(fn);
        if (!changed) break;
    }
}

int optimizer_run(IrModule *m, int level, char **err_out) {
    if (err_out) *err_out = NULL;
    if (!m) {
        if (err_out) *err_out = xdup("null IR module");
        return 0;
    }
    if (level < 0 || level > 1) {
        if (err_out) *err_out = xdup("unsupported optimization level");
        return 0;
    }
    if (level >= 1) {
        for (int f = 0; f < m->n_functions; f++) {
            optimize_fn(&m->functions[f], level);
        }
        if (getenv("SURU_DUMP_OPT")) ir_dump(m);
    }
    return 1;
}
