#include "suru/ir.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

/* ------------------------------------------------------------------ */
/*  Allocation helpers                                                  */
/* ------------------------------------------------------------------ */
static char *xstrdup(const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s) + 1;
    char *p = (char *)malloc(len);
    if (p) memcpy(p, s, len);
    return p;
}

static IrModule *module_new(void) {
    IrModule *m = (IrModule *)calloc(1, sizeof(IrModule));
    return m;
}

static IrFunction *module_add_function(IrModule *m, const char *name) {
    if (m->n_functions >= m->cap_functions) {
        m->cap_functions = m->cap_functions ? m->cap_functions * 2 : 4;
        m->functions = (IrFunction *)realloc(
            m->functions, (size_t)m->cap_functions * sizeof(IrFunction));
    }
    IrFunction *fn = &m->functions[m->n_functions++];
    memset(fn, 0, sizeof(*fn));
    fn->name = xstrdup(name);
    return fn;
}

static IrBlock *fn_add_block(IrFunction *fn, const char *label) {
    if (fn->n_blocks >= fn->cap_blocks) {
        fn->cap_blocks = fn->cap_blocks ? fn->cap_blocks * 2 : 4;
        fn->blocks = (IrBlock *)realloc(
            fn->blocks, (size_t)fn->cap_blocks * sizeof(IrBlock));
    }
    IrBlock *b = &fn->blocks[fn->n_blocks++];
    memset(b, 0, sizeof(*b));
    b->label = xstrdup(label);
    return b;
}

static IrInstr *block_add_instr(IrBlock *b) {
    if (b->n_instrs >= b->cap_instrs) {
        b->cap_instrs = b->cap_instrs ? b->cap_instrs * 2 : 8;
        b->instrs = (IrInstr *)realloc(
            b->instrs, (size_t)b->cap_instrs * sizeof(IrInstr));
    }
    IrInstr *in = &b->instrs[b->n_instrs++];
    memset(in, 0, sizeof(*in));
    in->dest = -1;
    in->a_temp = -1;
    in->b_temp = -1;
    return in;
}

/* ------------------------------------------------------------------ */
/*  Lowering state                                                      */
/* ------------------------------------------------------------------ */
typedef struct VarEntry {
    char *name;          /* source name (NULL = scope marker) */
    char *unique;        /* unique slot name                  */
    SuruType type;
    struct VarEntry *next;     /* scope stack link */
    struct VarEntry *all_next; /* all-entries link (for freeing) */
} VarEntry;

typedef struct LowerCtx {
    IrModule *module;
    IrFunction *fn;
    int block_idx;       /* current block index (realloc-safe) */
    int next_temp;
    int next_block;
    int next_var;        /* uniquifier counter */

    VarEntry *scope_top; /* scope stack (markers have name == NULL) */
    VarEntry *all_vars;  /* every entry, for freeing */

    int fail;
    char err[256];
} LowerCtx;

/* Current block pointer (must be re-fetched after any fn_add_block). */
static IrBlock *cur_block(LowerCtx *c) {
    return &c->fn->blocks[c->block_idx];
}

static int block_index_by_label(const IrFunction *fn, const char *label) {
    for (int i = 0; i < fn->n_blocks; i++) {
        if (strcmp(fn->blocks[i].label, label) == 0) return i;
    }
    return -1;
}

static int find_or_new_block_idx(IrFunction *fn, const char *label) {
    int idx = block_index_by_label(fn, label);
    if (idx >= 0) return idx;
    fn_add_block(fn, label);
    return fn->n_blocks - 1;
}

static void lerr(LowerCtx *c, int line, int col, const char *fmt, ...) {
    if (c->fail) return;
    va_list args;
    va_start(args, fmt);
    vsnprintf(c->err, sizeof(c->err), fmt, args);
    va_end(args);
    (void)line; (void)col;
    c->fail = 1;
}

static int new_temp(LowerCtx *c) { return c->next_temp++; }

/* Unique block label: "prefix<N>" with N from the shared counter. */
static void make_label(LowerCtx *c, char *buf, size_t cap, const char *prefix) {
    snprintf(buf, cap, "%s%d", prefix, c->next_block++);
}

static IrBlock *find_or_new_block(IrFunction *fn, const char *label) {
    for (int i = 0; i < fn->n_blocks; i++) {
        if (strcmp(fn->blocks[i].label, label) == 0) return &fn->blocks[i];
    }
    return fn_add_block(fn, label);
}

static void enter_scope(LowerCtx *c) {
    VarEntry *marker = (VarEntry *)calloc(1, sizeof(VarEntry));
    marker->name = NULL;      /* boundary marker */
    marker->unique = NULL;
    marker->next = c->scope_top;
    c->scope_top = marker;
    marker->all_next = c->all_vars;
    c->all_vars = marker;
}

static void leave_scope(LowerCtx *c) {
    while (c->scope_top && c->scope_top->name != NULL) {
        c->scope_top = c->scope_top->next;
    }
    if (c->scope_top) c->scope_top = c->scope_top->next; /* pop marker */
}

static VarEntry *lookup_var(LowerCtx *c, const char *name) {
    for (VarEntry *e = c->scope_top; e; e = e->next) {
        if (e->name && strcmp(e->name, name) == 0) return e;
    }
    return NULL;
}

static VarEntry *declare_var(LowerCtx *c, const char *name, SuruType type) {
    VarEntry *e = (VarEntry *)calloc(1, sizeof(VarEntry));
    e->name = xstrdup(name);
    char ubuf[128];
    snprintf(ubuf, sizeof(ubuf), "%s$%d", name, c->next_var++);
    e->unique = xstrdup(ubuf);
    e->type = type;
    e->next = c->scope_top;
    c->scope_top = e;
    e->all_next = c->all_vars;
    c->all_vars = e;
    return e;
}

static void free_vars(LowerCtx *c) {
    VarEntry *e = c->all_vars;
    while (e) {
        VarEntry *next = e->all_next;
        free(e->name);
        free(e->unique);
        free(e);
        e = next;
    }
    c->all_vars = NULL;
    c->scope_top = NULL;
}

/* ------------------------------------------------------------------ */
/*  Expression lowering                                                 */
/* ------------------------------------------------------------------ */
/* A lowered value: either a temp, or a var slot, or an immediate.
 * Type always known. */
typedef struct {
    int temp;            /* >=0 => temp %t<temp> */
    const char *var;     /* non-NULL => variable slot (borrowed) */
    long iconst;
    const char *text;    /* borrowed for const text */
    int is_const;        /* 1 => immediate (iconst/text/bool fields) */
    int bconst;
    SuruType type;
} Value;

static Value val_temp(int t, SuruType ty) {
    Value v; memset(&v, 0, sizeof(v));
    v.temp = t; v.type = ty;
    return v;
}
static Value val_var(const char *slot, SuruType ty) {
    Value v; memset(&v, 0, sizeof(v));
    v.temp = -1; v.var = slot; v.type = ty;
    return v;
}
static Value val_imm_int(long x) {
    Value v; memset(&v, 0, sizeof(v));
    v.temp = -1; v.is_const = 1; v.iconst = x; v.type = TYPE_INT;
    return v;
}
static Value val_imm_text(const char *s) {
    Value v; memset(&v, 0, sizeof(v));
    v.temp = -1; v.is_const = 1; v.text = s; v.type = TYPE_TEXT;
    return v;
}
static Value val_imm_bool(int b) {
    Value v; memset(&v, 0, sizeof(v));
    v.temp = -1; v.is_const = 1; v.bconst = b; v.type = TYPE_BOOL;
    return v;
}

static SuruType result_type_of_op(SuruOp op) {
    switch (op) {
        case OP_AND: case OP_OR: case OP_IS: case OP_DIFFERS_FROM:
        case OP_ABOVE: case OP_BELOW: case OP_AT_LEAST: case OP_AT_MOST:
            return TYPE_BOOL;
        default:
            return TYPE_INT;
    }
}

/* Materialize a Value into a temp if needed (constants become const instrs;
 * vars become loads). Returns temp index. */
static int materialize(LowerCtx *c, Value v) {
    if (v.temp >= 0) return v.temp;
    int t = new_temp(c);
    IrInstr *in = block_add_instr(cur_block(c));
    in->dest = t;
    in->dest_type = v.type;
    if (v.is_const) {
        if (v.type == TYPE_INT) { in->op = IR_CONST_I64; in->a_int = v.iconst; }
        else if (v.type == TYPE_TEXT) { in->op = IR_CONST_TEXT; in->a_text = xstrdup(v.text); }
        else { in->op = IR_CONST_BOOL; in->a_bool = v.bconst; }
    } else {
        in->op = IR_LOAD;
        in->target = xstrdup(v.var);
        in->a_var = v.var;
        in->a_type = v.type;
    }
    return t;
}

static Value lower_expr(LowerCtx *c, const AstNode *expr);

static Value lower_expr(LowerCtx *c, const AstNode *expr) {
    Value bad; memset(&bad, 0, sizeof(bad)); bad.temp = -1; bad.type = TYPE_ERROR;
    if (!expr || c->fail) return bad;

    switch (expr->kind) {
        case AST_INT_LIT:  return val_imm_int(expr->int_value);
        case AST_TEXT_LIT: return val_imm_text(expr->text_value);
        case AST_BOOL_LIT: return val_imm_bool(expr->bool_value);

        case AST_IDENT: {
            VarEntry *e = lookup_var(c, expr->ident_name);
            if (!e) {
                lerr(c, expr->line, expr->column,
                     "lowering: undefined variable '%s'", expr->ident_name);
                return bad;
            }
            return val_var(e->unique, e->type);
        }

        case AST_UNARY: {
            Value operand = lower_expr(c, expr->operand);
            if (c->fail) return bad;
            int ot = materialize(c, operand);
            int t = new_temp(c);
            IrInstr *in = block_add_instr(cur_block(c));
            in->op = IR_UNOP;
            in->dest = t;
            in->dest_type = (expr->op == OP_NOT) ? TYPE_BOOL : TYPE_INT;
            in->unop = expr->op;
            in->a_temp = ot;
            in->a_type = operand.type;
            return val_temp(t, in->dest_type);
        }

        case AST_BINARY: {
            Value lhs = lower_expr(c, expr->lhs);
            if (c->fail) return bad;
            Value rhs = lower_expr(c, expr->rhs);
            if (c->fail) return bad;
            int lt = materialize(c, lhs);
            int rt = materialize(c, rhs);
            int t = new_temp(c);
            IrInstr *in = block_add_instr(cur_block(c));
            in->op = IR_BINOP;
            in->dest = t;
            in->dest_type = result_type_of_op(expr->op);
            in->binop = expr->op;
            in->a_temp = lt; in->a_type = lhs.type;
            in->b_temp = rt; in->b_type = rhs.type;
            return val_temp(t, in->dest_type);
        }

        default:
            lerr(c, expr->line, expr->column, "lowering: unsupported expression");
            return bad;
    }
}

/* ------------------------------------------------------------------ */
/*  Statement lowering                                                  */
/* ------------------------------------------------------------------ */
static void lower_stmts(LowerCtx *c, AstNode **stmts, int n);
static void emit_store(LowerCtx *c, const char *slot, Value v, SuruType ty) {
    int t = materialize(c, v);
    IrInstr *in = block_add_instr(cur_block(c));
    in->op = IR_STORE;
    in->a_temp = t;
    in->a_type = ty;
    in->target = xstrdup(slot);
}

/*
 * lower_choose: structured lowering.
 *
 *   evaluate cond0 -> br cond, ARM_0, NEXT_1
 *   ARM_0: body; br MERGE
 *   NEXT_1: evaluate cond1 -> br cond, ARM_1, ...
 *   LAST_ARM (otherwise or final when body): br MERGE
 *   MERGE: (continuation)
 *
 * Each arm body gets its own scope.
 */
static void lower_choose(LowerCtx *c, const AstNode *choose) {
    char merge[64];
    make_label(c, merge, sizeof(merge), "choose_end");
    int merge_idx = find_or_new_block_idx(c->fn, merge);

    for (int i = 0; i < choose->n_arms; i++) {
        AstNode *arm = choose->arms[i];
        int is_last = (i == choose->n_arms - 1);

        if (arm->kind == AST_WHEN_ARM) {
            /* evaluate condition in the current block */
            Value cond = lower_expr(c, arm->cond);
            if (c->fail) return;
            int ct = materialize(c, cond);

            char arm_label[64], next_label[64];
            make_label(c, arm_label, sizeof(arm_label), "when");
            if (!is_last) {
                make_label(c, next_label, sizeof(next_label), "test");
            } else {
                snprintf(next_label, sizeof(next_label), "%s", merge);
            }

            int arm_idx = find_or_new_block_idx(c->fn, arm_label);
            int next_idx = find_or_new_block_idx(c->fn, next_label);

            IrInstr *br = block_add_instr(cur_block(c));
            br->op = IR_BR_COND;
            br->a_temp = ct;
            br->a_type = TYPE_BOOL;
            br->target = xstrdup(arm_label);
            br->target2 = xstrdup(next_label);

            /* arm body in its own block and scope */
            c->block_idx = arm_idx;
            enter_scope(c);
            lower_stmts(c, arm->body, arm->n_body);
            leave_scope(c);
            if (c->fail) return;

            IrInstr *to_merge = block_add_instr(cur_block(c));
            to_merge->op = IR_BR;
            to_merge->target = xstrdup(merge);

            c->block_idx = next_idx;
        } else if (arm->kind == AST_OTHERWISE_ARM) {
            /* fallthrough block: body runs here, then br merge */
            enter_scope(c);
            lower_stmts(c, arm->body, arm->n_body);
            leave_scope(c);
            if (c->fail) return;

            IrInstr *to_merge = block_add_instr(cur_block(c));
            to_merge->op = IR_BR;
            to_merge->target = xstrdup(merge);
            c->block_idx = merge_idx;
        }
    }
    c->block_idx = merge_idx;
}

static void lower_stmt(LowerCtx *c, const AstNode *stmt) {
    if (c->fail) return;
    switch (stmt->kind) {
        case AST_VAR_DECL: {
            Value v = lower_expr(c, stmt->init);
            if (c->fail) return;
            VarEntry *e = declare_var(c, stmt->name, v.type);
            emit_store(c, e->unique, v, v.type);
            break;
        }
        case AST_ASSIGN: {
            VarEntry *e = lookup_var(c, stmt->target);
            if (!e) {
                lerr(c, stmt->line, stmt->column,
                     "lowering: assignment to unknown variable '%s'", stmt->target);
                return;
            }
            Value v = lower_expr(c, stmt->expr);
            if (c->fail) return;
            emit_store(c, e->unique, v, e->type);
            break;
        }
        case AST_SHOW: {
            Value v = lower_expr(c, stmt->expr);
            if (c->fail) return;
            int t = materialize(c, v);
            IrInstr *in = block_add_instr(cur_block(c));
            in->op = IR_SHOW;
            in->a_temp = t;
            in->a_type = v.type;
            break;
        }
        case AST_INVOKE: {
            IrInstr *in = block_add_instr(cur_block(c));
            in->op = IR_CALL;
            in->target = xstrdup(stmt->name);
            break;
        }
        case AST_CHOOSE: {
            lower_choose(c, stmt);
            break;
        }
        default:
            lerr(c, stmt->line, stmt->column,
                 "lowering: unsupported statement");
            break;
    }
}

static void lower_stmts(LowerCtx *c, AstNode **stmts, int n) {
    for (int i = 0; i < n && !c->fail; i++) {
        lower_stmt(c, stmts[i]);
    }
}

/* ------------------------------------------------------------------ */
/*  Module lowering                                                     */
/* ------------------------------------------------------------------ */
IrModule *ir_lower(const AstNode *program) {
    if (!program || program->kind != AST_PROGRAM) return NULL;

    IrModule *m = module_new();

    for (int i = 0; i < program->n_functions; i++) {
        AstNode *fn_node = program->functions[i];

        LowerCtx ctx;
        memset(&ctx, 0, sizeof(ctx));
        ctx.module = m;
        ctx.next_temp = 0;
        ctx.next_block = 1; /* entry is b0 */
        ctx.next_var = 0;

        IrFunction *fn = module_add_function(m, fn_node->name);
        ctx.fn = fn;

        /* entry block */
        ctx.block_idx = 0;
        fn_add_block(fn, "entry");
        enter_scope(&ctx); /* function-level scope */

        lower_stmts(&ctx, fn_node->body, fn_node->n_body);

        /* terminate: add ret if the current block doesn't end with a
           terminator (indices, not pointers: fn->blocks may have grown) */
        if (!ctx.fail) {
            IrBlock *cb = cur_block(&ctx);
            IrInstr *last = cb->n_instrs > 0 ? &cb->instrs[cb->n_instrs - 1] : NULL;
            if (!last || (last->op != IR_RET && last->op != IR_BR &&
                          last->op != IR_BR_COND)) {
                IrInstr *ret = block_add_instr(cb);
                ret->op = IR_RET;
            }
        }

        /* Ensure all referenced blocks exist (merge/test blocks created lazily
           already); any block never terminated gets a ret appended. */
        for (int b = 0; b < fn->n_blocks; b++) {
            IrBlock *blk = &fn->blocks[b];
            IrInstr *last = blk->n_instrs ? &blk->instrs[blk->n_instrs - 1] : NULL;
            if (!last || (last->op != IR_RET && last->op != IR_BR &&
                          last->op != IR_BR_COND)) {
                IrInstr *ret = block_add_instr(blk);
                ret->op = IR_RET;
            }
        }

        leave_scope(&ctx);
        free_vars(&ctx);

        if (ctx.fail) {
            fprintf(stderr, "suru: IR lowering failed: %s\n", ctx.err);
            ir_free(m);
            return NULL;
        }
    }

    return m;
}

void ir_free(IrModule *m) {
    if (!m) return;
    for (int i = 0; i < m->n_functions; i++) {
        IrFunction *fn = &m->functions[i];
        free(fn->name);
        for (int b = 0; b < fn->n_blocks; b++) {
            for (int k = 0; k < fn->blocks[b].n_instrs; k++) {
                IrInstr *in = &fn->blocks[b].instrs[k];
                free((char *)in->target);
                free((char *)in->target2);
                if (in->op == IR_CONST_TEXT) free((char *)in->a_text);
            }
            free(fn->blocks[b].label);
            free(fn->blocks[b].instrs);
        }
        free(fn->blocks);
    }
    free(m->functions);
    free(m);
}

/* ------------------------------------------------------------------ */
/*  Verification                                                        */
/* ------------------------------------------------------------------ */
static int block_exists(const IrFunction *fn, const char *label) {
    if (!label) return 0;
    for (int i = 0; i < fn->n_blocks; i++) {
        if (strcmp(fn->blocks[i].label, label) == 0) return 1;
    }
    return 0;
}

static int fn_exists_ir(const IrModule *m, const char *name) {
    for (int i = 0; i < m->n_functions; i++) {
        if (strcmp(m->functions[i].name, name) == 0) return 1;
    }
    return 0;
}

int ir_verify(const IrModule *m, char **err_out) {
    if (err_out) *err_out = NULL;
    if (!m) {
        if (err_out) *err_out = xstrdup("null IR module");
        return 0;
    }

    /* temp type table per function (reset per fn) */
    int max_temps = 1024;

    for (int fi = 0; fi < m->n_functions; fi++) {
        const IrFunction *fn = &m->functions[fi];
        int n_temps = 0;
        SuruType *temp_types = (SuruType *)calloc((size_t)max_temps, sizeof(SuruType));
        int has_entry = 0;

        for (int bi = 0; bi < fn->n_blocks; bi++) {
            const IrBlock *blk = &fn->blocks[bi];
            if (strcmp(blk->label, "entry") == 0) has_entry = 1;

            /* exactly one terminator, and it must be last */
            int n_term = 0;
            for (int k = 0; k < blk->n_instrs; k++) {
                IrOp op = blk->instrs[k].op;
                if (op == IR_BR || op == IR_BR_COND || op == IR_RET) n_term++;
                if ((op == IR_BR || op == IR_BR_COND || op == IR_RET) &&
                    k != blk->n_instrs - 1) {
                    if (err_out) *err_out = xstrdup("terminator not last in block");
                    free(temp_types);
                    return 0;
                }
                if (blk->instrs[k].dest >= n_temps) {
                    n_temps = blk->instrs[k].dest + 1;
                }
            }
            if (n_term != 1) {
                if (err_out) *err_out = xstrdup("block must end with exactly one terminator");
                free(temp_types);
                return 0;
            }
            if (blk->n_instrs == 0 && n_term == 0) {
                if (err_out) *err_out = xstrdup("empty block without terminator");
                free(temp_types);
                return 0;
            }

            for (int k = 0; k < blk->n_instrs; k++) {
                const IrInstr *in = &blk->instrs[k];

                /* record/check temp operands defined? (lightweight check) */
                if (in->a_temp >= 0 && in->a_temp >= n_temps) {
                    if (err_out) *err_out = xstrdup("use of undefined temporary");
                    free(temp_types);
                    return 0;
                }
                if (in->b_temp >= 0 && in->b_temp >= n_temps) {
                    if (err_out) *err_out = xstrdup("use of undefined temporary");
                    free(temp_types);
                    return 0;
                }
                if (in->dest >= 0) {
                    if (in->dest >= max_temps) {
                        /* sparse temp indices; allow */
                    } else {
                        temp_types[in->dest] = in->dest_type;
                    }
                }

                /* binop/unop operand type checks */
                if (in->op == IR_BINOP) {
                    SuruOp o = in->binop;
                    if (o == OP_AND || o == OP_OR) {
                        if (in->a_type != TYPE_BOOL || in->b_type != TYPE_BOOL) {
                            if (err_out) *err_out = xstrdup("logical op requires Bool operands");
                            free(temp_types);
                            return 0;
                        }
                    } else if (o == OP_IS || o == OP_DIFFERS_FROM) {
                        if (in->a_type != in->b_type) {
                            if (err_out) *err_out = xstrdup("equality requires same operand types");
                            free(temp_types);
                            return 0;
                        }
                    } else {
                        if (in->a_type != TYPE_INT || in->b_type != TYPE_INT) {
                            if (err_out) *err_out = xstrdup("arithmetic/comparison requires Int operands");
                            free(temp_types);
                            return 0;
                        }
                    }
                }
                if (in->op == IR_UNOP) {
                    if (in->unop == OP_NOT && in->a_type != TYPE_BOOL) {
                        if (err_out) *err_out = xstrdup("'not' requires Bool operand");
                        free(temp_types);
                        return 0;
                    }
                    if (in->unop == OP_MINUS && in->a_type != TYPE_INT) {
                        if (err_out) *err_out = xstrdup("unary minus requires Int operand");
                        free(temp_types);
                        return 0;
                    }
                }

                /* labels / functions exist */
                if (in->op == IR_BR && !block_exists(fn, in->target)) {
                    if (err_out) *err_out = xstrdup("branch to unknown label");
                    free(temp_types);
                    return 0;
                }
                if (in->op == IR_BR_COND) {
                    if (!block_exists(fn, in->target) ||
                        !block_exists(fn, in->target2)) {
                        if (err_out) *err_out = xstrdup("branch to unknown label");
                        free(temp_types);
                        return 0;
                    }
                    if (in->a_type != TYPE_BOOL) {
                        if (err_out) *err_out = xstrdup("conditional branch requires Bool");
                        free(temp_types);
                        return 0;
                    }
                }
                if (in->op == IR_CALL && !fn_exists_ir(m, in->target)) {
                    if (err_out) *err_out = xstrdup("call to unknown function");
                    free(temp_types);
                    return 0;
                }
            }
        }

        if (!has_entry) {
            if (err_out) *err_out = xstrdup("function has no entry block");
            free(temp_types);
            return 0;
        }
        free(temp_types);
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/*  Dump                                                                */
/* ------------------------------------------------------------------ */
static const char *ir_op_name(SuruOp op) {
    switch (op) {
        case OP_PLUS: return "add";
        case OP_MINUS: return "sub";
        case OP_TIMES: return "mul";
        case OP_DIVIDED_BY: return "div";
        case OP_REMAINDER_OF: return "mod";
        case OP_ABOVE: return "gt";
        case OP_BELOW: return "lt";
        case OP_AT_LEAST: return "ge";
        case OP_AT_MOST: return "le";
        case OP_IS: return "eq";
        case OP_DIFFERS_FROM: return "ne";
        case OP_AND: return "and";
        case OP_OR: return "or";
        case OP_NOT: return "not";
        default: return "?";
    }
}

void ir_dump(const IrModule *m) {
    if (!m) return;
    for (int fi = 0; fi < m->n_functions; fi++) {
        const IrFunction *fn = &m->functions[fi];
        printf("fn %s\n", fn->name);
        for (int bi = 0; bi < fn->n_blocks; bi++) {
            const IrBlock *blk = &fn->blocks[bi];
            printf("%s:\n", blk->label);
            for (int k = 0; k < blk->n_instrs; k++) {
                const IrInstr *in = &blk->instrs[k];
                printf("  ");
                switch (in->op) {
                    case IR_CONST_I64:
                        printf("%%t%d = const.i64 %ld", in->dest, in->a_int);
                        break;
                    case IR_CONST_TEXT:
                        printf("%%t%d = const.text \"%s\"", in->dest, in->a_text ? in->a_text : "");
                        break;
                    case IR_CONST_BOOL:
                        printf("%%t%d = const.bool %s", in->dest, in->a_bool ? "true" : "false");
                        break;
                    case IR_LOAD:
                        printf("%%t%d = load %s", in->dest, in->target ? in->target : "?");
                        break;
                    case IR_STORE:
                        printf("store %s, %%t%d", in->target ? in->target : "?", in->a_temp);
                        break;
                    case IR_BINOP:
                        printf("%%t%d = binop %s, %%t%d, %%t%d",
                               in->dest, ir_op_name(in->binop), in->a_temp, in->b_temp);
                        break;
                    case IR_UNOP:
                        printf("%%t%d = unop %s, %%t%d",
                               in->dest, ir_op_name(in->unop), in->a_temp);
                        break;
                    case IR_CALL:
                        printf("call %s", in->target ? in->target : "?");
                        break;
                    case IR_SHOW:
                        printf("show %%t%d (%s)", in->a_temp,
                               suru_type_to_string(in->a_type));
                        break;
                    case IR_BR_COND:
                        printf("br %%t%d, %s, %s", in->a_temp,
                               in->target ? in->target : "?",
                               in->target2 ? in->target2 : "?");
                        break;
                    case IR_BR:
                        printf("br %s", in->target ? in->target : "?");
                        break;
                    case IR_RET:
                        printf("ret");
                        break;
                }
                printf("\n");
            }
        }
        printf("\n");
    }
}
