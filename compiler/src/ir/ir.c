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
    fn->ret_type = TYPE_NOTHING;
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
    int global;          /* 1 => module-level variable */
    struct VarEntry *next;     /* scope stack link */
    struct VarEntry *all_next; /* all-entries link (for freeing) */
} VarEntry;

/*
 * Loop context for leave/skip lowering: while lowering a loop body we
 * know the condition block (skip target) and exit block (leave target).
 */
typedef struct LoopCtx {
    int cond_idx;
    int exit_idx;
    struct LoopCtx *parent;
} LoopCtx;

typedef struct LowerCtx {
    IrModule *module;
    IrFunction *fn;
    int block_idx;       /* current block index (realloc-safe) */
    int next_temp;
    int next_block;
    int next_var;        /* uniquifier counter */

    VarEntry *scope_top; /* scope stack (markers have name == NULL) */
    VarEntry *all_vars;  /* every entry, for freeing */

    /* module-level (global) variable slots, shared across functions */
    VarEntry *global_vars;        /* lookup within one function lowering */
    VarEntry *global_all;         /* all global entries (free at end)  */

    LoopCtx *loop;
    SuruType cur_ret;

    int fail;
    char err[256];
} LowerCtx;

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

/* Unique block label: "prefix<N>" with N from the shared counter. */
static void make_label(LowerCtx *c, char *buf, size_t cap, const char *prefix) {
    snprintf(buf, cap, "%s%d", prefix, c->next_block++);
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

static VarEntry *scope_lookup(LowerCtx *c, const char *name) {
    for (VarEntry *e = c->scope_top; e; e = e->next) {
        if (e->name && strcmp(e->name, name) == 0) return e;
    }
    for (VarEntry *e = c->global_vars; e; e = e->next) {
        if (e->name && strcmp(e->name, name) == 0) return e;
    }
    return NULL;
}

static VarEntry *declare_var(LowerCtx *c, const char *name, SuruType type,
                             int global) {
    VarEntry *e = (VarEntry *)calloc(1, sizeof(VarEntry));
    e->name = xstrdup(name);
    char ubuf[128];
    snprintf(ubuf, sizeof(ubuf), "%s$%d", name, c->next_var++);
    e->unique = xstrdup(ubuf);
    e->type = type;
    e->global = global;
    if (global) {
        e->next = c->global_vars;
        c->global_vars = e;
    } else {
        e->next = c->scope_top;
        c->scope_top = e;
    }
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
    c->global_vars = NULL;
}

/* ------------------------------------------------------------------ */
/*  Expression lowering                                                 */
/* ------------------------------------------------------------------ */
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

/* Materialize a Value into a temp (constants become const instrs;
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

/* Look up a callee signature in the module (for return type of calls). */
static SuruType call_return_type(LowerCtx *c, const char *name) {
    for (int i = 0; i < c->module->n_functions; i++) {
        if (strcmp(c->module->functions[i].name, name) == 0) {
            return c->module->functions[i].ret_type;
        }
    }
    return TYPE_NOTHING;
}

static Value lower_call(LowerCtx *c, const AstNode *call) {
    Value bad; memset(&bad, 0, sizeof(bad)); bad.temp = -1; bad.type = TYPE_ERROR;

    int n = call->n_args;
    int *arg_temps = NULL;
    if (n > 0) arg_temps = (int *)calloc((size_t)n, sizeof(int));
    for (int i = 0; i < n; i++) {
        Value a = lower_expr(c, call->args[i]);
        if (c->fail) { free(arg_temps); return bad; }
        arg_temps[i] = materialize(c, a);
    }

    SuruType rt = call_return_type(c, call->name);
    IrInstr *in = block_add_instr(cur_block(c));
    in->op = IR_CALL;
    in->target = xstrdup(call->name);
    in->arg_temps = arg_temps;
    in->n_args = n;
    in->a_type = rt;
    if (rt != TYPE_NOTHING && rt != TYPE_ERROR) {
        in->dest = new_temp(c);
        in->dest_type = rt;
        return val_temp(in->dest, rt);
    }
    return val_temp(-1, rt);
}

static Value lower_expr(LowerCtx *c, const AstNode *expr) {
    Value bad; memset(&bad, 0, sizeof(bad)); bad.temp = -1; bad.type = TYPE_ERROR;
    if (!expr || c->fail) return bad;

    switch (expr->kind) {
        case AST_INT_LIT:  return val_imm_int(expr->int_value);
        case AST_TEXT_LIT: return val_imm_text(expr->text_value);
        case AST_BOOL_LIT: return val_imm_bool(expr->bool_value);

        case AST_IDENT: {
            VarEntry *e = scope_lookup(c, expr->ident_name);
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
            int rt_ = materialize(c, rhs);
            int t = new_temp(c);
            IrInstr *in = block_add_instr(cur_block(c));
            in->op = IR_BINOP;
            in->dest = t;
            in->dest_type = result_type_of_op(expr->op);
            in->binop = expr->op;
            in->a_temp = lt; in->a_type = lhs.type;
            in->b_temp = rt_; in->b_type = rhs.type;
            return val_temp(t, in->dest_type);
        }

        case AST_CALL_EXPR:
            return lower_call(c, expr);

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

static void lower_choose(LowerCtx *c, const AstNode *choose) {
    char merge[64];
    make_label(c, merge, sizeof(merge), "choose_end");
    int merge_idx = find_or_new_block_idx(c->fn, merge);

    for (int i = 0; i < choose->n_arms; i++) {
        AstNode *arm = choose->arms[i];
        int is_last = (i == choose->n_arms - 1);

        if (arm->kind == AST_WHEN_ARM) {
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

            c->block_idx = arm_idx;
            enter_scope(c);
            lower_stmts(c, arm->body, arm->n_body);
            leave_scope(c);
            if (c->fail) return;

            /* If the arm body already returned, don't emit a dead br. */
            IrBlock *ab = &c->fn->blocks[c->block_idx];
            if (ab->n_instrs == 0 ||
                ab->instrs[ab->n_instrs - 1].op != IR_RET) {
                IrInstr *to_merge = block_add_instr(cur_block(c));
                to_merge->op = IR_BR;
                to_merge->target = xstrdup(merge);
            }

            c->block_idx = next_idx;
        } else if (arm->kind == AST_OTHERWISE_ARM) {
            enter_scope(c);
            lower_stmts(c, arm->body, arm->n_body);
            leave_scope(c);
            if (c->fail) return;

            IrBlock *ab = &c->fn->blocks[c->block_idx];
            if (ab->n_instrs == 0 || ab->instrs[ab->n_instrs - 1].op != IR_RET) {
                IrInstr *to_merge = block_add_instr(cur_block(c));
                to_merge->op = IR_BR;
                to_merge->target = xstrdup(merge);
            }
            c->block_idx = merge_idx;
        }
    }
    c->block_idx = merge_idx;
}

static void lower_repeat(LowerCtx *c, const AstNode *rep) {
    /* Blocks:
     *   current block (pre-loop) -- br --> cond block
     *   cond block: evaluate cond; brc cond, body, exit
     *   body block: stmts; br cond   (leave -> br exit, skip -> br cond)
     *   exit block: (continuation)
     */
    char cond_label[64], body_label[64], exit_label[64];
    make_label(c, cond_label, sizeof(cond_label), "loop_cond");
    make_label(c, body_label, sizeof(body_label), "loop_body");
    make_label(c, exit_label, sizeof(exit_label), "loop_exit");

    int cond_idx = find_or_new_block_idx(c->fn, cond_label);
    int body_idx = find_or_new_block_idx(c->fn, body_label);
    int exit_idx = find_or_new_block_idx(c->fn, exit_label);

    /* pre-loop: jump to condition */
    {
        IrInstr *br = block_add_instr(cur_block(c));
        br->op = IR_BR;
        br->target = xstrdup(cond_label);
    }

    /* condition block */
    c->block_idx = cond_idx;
    Value cond = lower_expr(c, rep->cond);
    if (c->fail) return;
    int ct = materialize(c, cond);
    {
        IrInstr *brc = block_add_instr(cur_block(c));
        brc->op = IR_BR_COND;
        brc->a_temp = ct;
        brc->a_type = TYPE_BOOL;
        brc->target = xstrdup(body_label);
        brc->target2 = xstrdup(exit_label);
    }

    /* body block (new scope), with loop context for leave/skip */
    c->block_idx = body_idx;
    enter_scope(c);
    LoopCtx lc;
    lc.cond_idx = cond_idx;
    lc.exit_idx = exit_idx;
    lc.parent = c->loop;
    c->loop = &lc;

    lower_stmts(c, rep->body, rep->n_body);

    c->loop = lc.parent;
    leave_scope(c);
    if (c->fail) return;

    /* back-edge unless body already terminated with ret/br to exit */
    {
        IrBlock *ab = &c->fn->blocks[c->block_idx];
        int needs_back_edge = 1;
        if (ab->n_instrs > 0) {
            IrOp last = ab->instrs[ab->n_instrs - 1].op;
            if (last == IR_RET || last == IR_BR || last == IR_BR_COND) {
                needs_back_edge = 0;
            }
        }
        if (needs_back_edge) {
            IrInstr *back = block_add_instr(cur_block(c));
            back->op = IR_BR;
            back->target = xstrdup(cond_label);
        }
    }

    c->block_idx = exit_idx;
}

static void lower_stmt(LowerCtx *c, const AstNode *stmt) {
    if (c->fail) return;
    switch (stmt->kind) {
        case AST_VAR_DECL: {
            Value v = lower_expr(c, stmt->init);
            if (c->fail) return;
            /* global if declared at module top level (in_function == 0 is
             * tracked via cur_ret? No — use scope depth: declare_var with
             * global=1 only when called from the entry function scan (see
             * ir_lower). Here stmt is inside a function or top-level
             * statements; the flag is set by callers via c->in_top. */
            VarEntry *e = declare_var(c, stmt->name, v.type,
                                      c->in_top_level ? 1 : 0);
            emit_store(c, e->unique, v, v.type);
            break;
        }
        case AST_ASSIGN: {
            VarEntry *e = scope_lookup(c, stmt->target);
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
        case AST_GIVE: {
            IrInstr *ret = block_add_instr(cur_block(c));
            ret->op = IR_RET;
            if (stmt->expr) {
                Value v = lower_expr(c, stmt->expr);
                if (c->fail) return;
                int t = materialize(c, v);
                ret->a_temp = t;
                ret->a_type = v.type;
                ret->dest_type = v.type;
            } else {
                ret->dest = -1;
                ret->a_type = TYPE_NOTHING;
            }
            break;
        }
        case AST_INVOKE: {
            (void)lower_call(c, stmt);
            /* lower_call for Nothing functions emits no dest temp; for
             * value-returning functions the value is discarded. */
            break;
        }
        case AST_CHOOSE: {
            lower_choose(c, stmt);
            break;
        }
        case AST_REPEAT: {
            lower_repeat(c, stmt);
            break;
        }
        case AST_LEAVE: {
            if (!c->loop) {
                lerr(c, stmt->line, stmt->column,
                     "lowering: 'leave repeat' outside a loop");
                return;
            }
            IrInstr *br = block_add_instr(cur_block(c));
            br->op = IR_BR;
            char tmp[32];
            snprintf(tmp, sizeof(tmp), "%s",
                     c->fn->blocks[c->loop->exit_idx].label);
            br->target = xstrdup(tmp);
            break;
        }
        case AST_SKIP: {
            if (!c->loop) {
                lerr(c, stmt->line, stmt->column,
                     "lowering: 'skip repeat' outside a loop");
                return;
            }
            IrInstr *br = block_add_instr(cur_block(c));
            br->op = IR_BR;
            char tmp[32];
            snprintf(tmp, sizeof(tmp), "%s",
                     c->fn->blocks[c->loop->cond_idx].label);
            br->target = xstrdup(tmp);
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

    /* Pre-register every function signature (forward calls, recursion). */
    for (int i = 0; i < program->n_functions; i++) {
        AstNode *fn_node = program->functions[i];
        IrFunction *fn = module_add_function(m, fn_node->name);
        fn->ret_type = fn_node->ret_type;
        fn->n_params = fn_node->n_params;
        if (fn_node->n_params > 0) {
            fn->params = (IrParam *)calloc((size_t)fn_node->n_params, sizeof(IrParam));
            for (int p = 0; p < fn_node->n_params; p++) {
                fn->params[p].name = xstrdup(fn_node->params[p]->name);
                fn->params[p].type = fn_node->params[p]->param_type;
            }
        }
    }

    /* Global variable table (name -> entry), built once so every function
     * sees the same slots. Entries hold the uniquified unique name. */
    LowerCtx gctx;
    memset(&gctx, 0, sizeof(gctx));
    gctx.module = m;
    gctx.in_top_level = 1;

    /* Each function gets its own LowerCtx sharing the global table. */
    /* Pass 1: declare top-level variables (in source order) so function
     * lowering can resolve them as globals. */
    for (int i = 0; i < program->n_body; i++) {
        AstNode *stmt = program->body[i];
        if (stmt->kind == AST_VAR_DECL) {
            /* type from semantic analysis: recomputed cheaply below in
             * pass 2; here we only need the name/slot. We store the
             * entry with placeholder type, fixed in pass 2. */
            (void)declare_var(&gctx, stmt->name, TYPE_ERROR, 1);
        }
    }
    VarEntry *global_table = gctx.global_vars;

    /* We need each global's type: derive by lowering top-level initializers
     * in order (they may reference earlier globals). Do that in the entry
     * function lowering and patch the shared table entries' types there.
     * Simpler: compute types in pass 1 by a mini evaluator over the
     * initializer expression's head kind when it's a literal/ident... but
     * initializers can be arbitrary expressions. Lowering the entry
     * function first fixes types; other functions then see correct types
     * for their load/store typing. So: lower entry FIRST (index -1),
     * then the declared functions. Module order: entry first is fine for
     * dumps and backend (backend maps by name). */

    LowerCtx entry_ctx;
    memset(&entry_ctx, 0, sizeof(entry_ctx));
    entry_ctx.module = m;
    entry_ctx.next_temp = 0;
    entry_ctx.next_block = 1;
    entry_ctx.next_var = 0;
    entry_ctx.global_vars = global_table;
    entry_ctx.in_top_level = 1;
    entry_ctx.cur_ret = TYPE_NOTHING;

    IrFunction *entry = module_add_function(m, "_suru_entry");
    entry->ret_type = TYPE_NOTHING;
    entry_ctx.fn = entry;
    entry_ctx.block_idx = 0;
    fn_add_block(entry, "entry");
    enter_scope(&entry_ctx);

    /* Lower top-level statements; this declares globals with real types
     * (via declare_var with global=1 in lower_stmt when in_top_level). */
    /* Note: pass-1 placeholders already exist in global_table with
     * TYPE_ERROR; lower_stmt's declare_var will add shadow duplicates.
     * To avoid duplicates, lookup_var finds locals first, then globals:
     * statements must resolve to the live global entries. We therefore
     * do NOT pre-declare; instead clear the placeholder table and let
     * entry lowering create real entries, then copy them to functions. */
    entry_ctx.global_vars = NULL; /* discard placeholders (leak-safe: fixed below) */
    /* free placeholder chain properly */
    {
        VarEntry *e = global_table;
        while (e) { VarEntry *nx = e->next; free(e->name); free(e->unique); free(e); e = nx; }
    }
    /* placeholder entries were also in gctx.all_vars — drop that list
     * (their nodes are freed above; clear pointers). */
    gctx.all_vars = NULL;
    gctx.global_vars = NULL;
    global_table = NULL;

    lower_stmts(&entry_ctx, program->body, program->n_body);

    if (!entry_ctx.fail) {
        IrBlock *cb = cur_block(&entry_ctx);
        IrInstr *last = cb->n_instrs > 0 ? &cb->instrs[cb->n_instrs - 1] : NULL;
        if (!last || (last->op != IR_RET && last->op != IR_BR &&
                      last->op != IR_BR_COND)) {
            IrInstr *ret = block_add_instr(cb);
            ret->op = IR_RET;
        }
    }

    /* Terminate every entry block. */
    for (int b = 0; b < entry->n_blocks; b++) {
        IrBlock *blk = &entry->blocks[b];
        IrInstr *last = blk->n_instrs ? &blk->instrs[blk->n_instrs - 1] : NULL;
        if (!last || (last->op != IR_RET && last->op != IR_BR &&
                      last->op != IR_BR_COND)) {
            IrInstr *ret = block_add_instr(blk);
            ret->op = IR_RET;
        }
    }

    leave_scope(&entry_ctx);

    /* Preserve the globals created during entry lowering for functions.
     * entry_ctx.global_vars is the chain; its entries are ALSO in
     * entry_ctx.all_vars. Detach the global chain before freeing locals. */
    VarEntry *shared_globals = entry_ctx.global_vars;
    entry_ctx.global_vars = NULL;

    if (entry_ctx.fail) {
        fprintf(stderr, "suru: IR lowering failed: %s\n", entry_ctx.err);
        /* free locals of entry (keeps shared globals alive for cleanup) */
        {
            VarEntry *e = entry_ctx.all_vars;
            while (e) {
                VarEntry *nx = e->all_next;
                int is_shared = 0;
                for (VarEntry *s = shared_globals; s; s = s->next)
                    if (s == e) is_shared = 1;
                if (!is_shared) { free(e->name); free(e->unique); free(e); }
                e = nx;
            }
        }
        {
            VarEntry *e = shared_globals;
            while (e) { VarEntry *nx = e->next; free(e->name); free(e->unique); free(e); e = nx; }
        }
        ir_free(m);
        return NULL;
    }

    /* Lower each declared function. */
    for (int i = 0; i < program->n_functions; i++) {
        AstNode *fn_node = program->functions[i];
        IrFunction *fn = NULL;
        for (int f = 0; f < m->n_functions; f++) {
            if (strcmp(m->functions[f].name, fn_node->name) == 0) { fn = &m->functions[f]; break; }
        }
        if (!fn) continue;

        LowerCtx ctx;
        memset(&ctx, 0, sizeof(ctx));
        ctx.module = m;
        ctx.next_temp = 0;
        ctx.next_block = 1;
        ctx.next_var = 1000; /* distinct uniquifier range for locals */
        ctx.fn = fn;
        ctx.global_vars = shared_globals;
        ctx.in_top_level = 0;
        ctx.cur_ret = fn_node->ret_type;

        ctx.block_idx = 0;
        fn_add_block(fn, "entry");
        enter_scope(&ctx);

        /* Parameters are immutable bindings with real types. */
        for (int p = 0; p < fn_node->n_params; p++) {
            declare_var(&ctx, fn_node->params[p]->name,
                        fn_node->params[p]->param_type, 0);
        }

        lower_stmts(&ctx, fn_node->body, fn_node->n_body);

        if (!ctx.fail) {
            IrBlock *cb = cur_block(&ctx);
            IrInstr *last = cb->n_instrs > 0 ? &cb->instrs[cb->n_instrs - 1] : NULL;
            if (!last || (last->op != IR_RET && last->op != IR_BR &&
                          last->op != IR_BR_COND)) {
                IrInstr *ret = block_add_instr(cb);
                ret->op = IR_RET;
                ret->a_type = fn_node->ret_type;
            }
        }

        for (int b = 0; b < fn->n_blocks; b++) {
            IrBlock *blk = &fn->blocks[b];
            IrInstr *last = blk->n_instrs ? &blk->instrs[blk->n_instrs - 1] : NULL;
            if (!last || (last->op != IR_RET && last->op != IR_BR &&
                          last->op != IR_BR_COND)) {
                IrInstr *ret = block_add_instr(blk);
                ret->op = IR_RET;
                ret->a_type = fn_node->ret_type;
            }
        }

        leave_scope(&ctx);
        /* free locals only (shared globals stay for later functions) */
        {
            VarEntry *e = ctx.all_vars;
            while (e) {
                VarEntry *nx = e->all_next;
                int is_shared = 0;
                for (VarEntry *s = shared_globals; s; s = s->next)
                    if (s == e) is_shared = 1;
                if (!is_shared) { free(e->name); free(e->unique); free(e); }
                e = nx;
            }
        }

        if (ctx.fail) {
            fprintf(stderr, "suru: IR lowering failed: %s\n", ctx.err);
            {
                VarEntry *e = shared_globals;
                while (e) { VarEntry *nx = e->next; free(e->name); free(e->unique); free(e); e = nx; }
            }
            ir_free(m);
            return NULL;
        }
    }

    /* Free entry locals (not shared globals), then the globals. */
    {
        VarEntry *e = entry_ctx.all_vars;
        while (e) {
            VarEntry *nx = e->all_next;
            int is_shared = 0;
            for (VarEntry *s = shared_globals; s; s = s->next)
                if (s == e) is_shared = 1;
            if (!is_shared) { free(e->name); free(e->unique); free(e); }
            e = nx;
        }
    }
    {
        VarEntry *e = shared_globals;
        while (e) { VarEntry *nx = e->next; free(e->name); free(e->unique); free(e); e = nx; }
    }

    return m;
}

void ir_free(IrModule *m) {
    if (!m) return;
    for (int i = 0; i < m->n_functions; i++) {
        IrFunction *fn = &m->functions[i];
        free(fn->name);
        for (int p = 0; p < fn->n_params; p++) free(fn->params[p].name);
        free(fn->params);
        for (int b = 0; b < fn->n_blocks; b++) {
            for (int k = 0; k < fn->blocks[b].n_instrs; k++) {
                IrInstr *in = &fn->blocks[b].instrs[k];
                free((char *)in->target);
                free((char *)in->target2);
                free(in->arg_temps);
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

static IrFunction *find_fn_ir(const IrModule *m, const char *name) {
    for (int i = 0; i < m->n_functions; i++) {
        if (strcmp(m->functions[i].name, name) == 0) return &m->functions[i];
    }
    return NULL;
}

static int fail_v(char **err_out, const char *msg) {
    if (err_out) *err_out = xstrdup(msg);
    return 0;
}

int ir_verify(const IrModule *m, char **err_out) {
    if (err_out) *err_out = NULL;
    if (!m) return fail_v(err_out, "null IR module");

    const int max_temps_cap = 65536;
    SuruType *temp_types = (SuruType *)calloc((size_t)max_temps_cap, sizeof(SuruType));

    for (int fi = 0; fi < m->n_functions; fi++) {
        const IrFunction *fn = &m->functions[fi];
        int n_temps = 0;
        int has_entry = 0;
        memset(temp_types, 0, (size_t)max_temps_cap * sizeof(SuruType));

        for (int bi = 0; bi < fn->n_blocks; bi++) {
            const IrBlock *blk = &fn->blocks[bi];
            if (strcmp(blk->label, "entry") == 0) has_entry = 1;

            int n_term = 0;
            for (int k = 0; k < blk->n_instrs; k++) {
                IrOp op = blk->instrs[k].op;
                if (op == IR_BR || op == IR_BR_COND || op == IR_RET) n_term++;
                if ((op == IR_BR || op == IR_BR_COND || op == IR_RET) &&
                    k != blk->n_instrs - 1) {
                    free(temp_types);
                    return fail_v(err_out, "terminator not last in block");
                }
                if (blk->instrs[k].dest >= n_temps) n_temps = blk->instrs[k].dest + 1;
            }
            if (n_term != 1) {
                free(temp_types);
                return fail_v(err_out, "block must end with exactly one terminator");
            }

            for (int k = 0; k < blk->n_instrs; k++) {
                const IrInstr *in = &blk->instrs[k];

                if (in->a_temp >= 0 && in->a_temp >= n_temps) {
                    free(temp_types);
                    return fail_v(err_out, "use of undefined temporary");
                }
                if (in->b_temp >= 0 && in->b_temp >= n_temps) {
                    free(temp_types);
                    return fail_v(err_out, "use of undefined temporary");
                }
                for (int a = 0; a < in->n_args; a++) {
                    if (in->arg_temps[a] >= n_temps) {
                        free(temp_types);
                        return fail_v(err_out, "call argument use of undefined temporary");
                    }
                }
                if (in->dest >= 0 && in->dest < max_temps_cap) {
                    temp_types[in->dest] = in->dest_type;
                }

                if (in->op == IR_BINOP) {
                    SuruOp o = in->binop;
                    if (o == OP_AND || o == OP_OR) {
                        if (in->a_type != TYPE_BOOL || in->b_type != TYPE_BOOL) {
                            free(temp_types);
                            return fail_v(err_out, "logical op requires Bool operands");
                        }
                    } else if (o == OP_IS || o == OP_DIFFERS_FROM) {
                        if (in->a_type != in->b_type) {
                            free(temp_types);
                            return fail_v(err_out, "equality requires same operand types");
                        }
                    } else {
                        if (in->a_type != TYPE_INT || in->b_type != TYPE_INT) {
                            free(temp_types);
                            return fail_v(err_out, "arithmetic/comparison requires Int operands");
                        }
                    }
                }
                if (in->op == IR_UNOP) {
                    if (in->unop == OP_NOT && in->a_type != TYPE_BOOL) {
                        free(temp_types);
                        return fail_v(err_out, "'not' requires Bool operand");
                    }
                    if (in->unop == OP_MINUS && in->a_type != TYPE_INT) {
                        free(temp_types);
                        return fail_v(err_out, "unary minus requires Int operand");
                    }
                }

                if (in->op == IR_BR && !block_exists(fn, in->target)) {
                    free(temp_types);
                    return fail_v(err_out, "branch to unknown label");
                }
                if (in->op == IR_BR_COND) {
                    if (!block_exists(fn, in->target) ||
                        !block_exists(fn, in->target2)) {
                        free(temp_types);
                        return fail_v(err_out, "branch to unknown label");
                    }
                    if (in->a_type != TYPE_BOOL) {
                        free(temp_types);
                        return fail_v(err_out, "conditional branch requires Bool");
                    }
                }
                if (in->op == IR_CALL) {
                    const IrFunction *callee = find_fn_ir(m, in->target);
                    if (!callee) {
                        free(temp_types);
                        return fail_v(err_out, "call to unknown function");
                    }
                    if (in->n_args != callee->n_params) {
                        free(temp_types);
                        return fail_v(err_out, "call arity does not match callee signature");
                    }
                    if (in->dest >= 0 && in->dest_type != callee->ret_type) {
                        free(temp_types);
                        return fail_v(err_out, "call result type does not match callee return type");
                    }
                }
                if (in->op == IR_RET) {
                    if (fn->ret_type == TYPE_NOTHING) {
                        if (in->a_temp >= 0) {
                            free(temp_types);
                            return fail_v(err_out, "Nothing function returns a value");
                        }
                    } else {
                        if (in->a_temp < 0) {
                            free(temp_types);
                            return fail_v(err_out, "typed function requires a returned value");
                        }
                        if (in->a_type != fn->ret_type) {
                            free(temp_types);
                            return fail_v(err_out, "return type does not match function signature");
                        }
                    }
                }
            }
        }

        if (!has_entry) {
            free(temp_types);
            return fail_v(err_out, "function has no entry block");
        }
    }
    free(temp_types);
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
        printf("fn %s(", fn->name);
        for (int p = 0; p < fn->n_params; p++) {
            if (p) printf(", ");
            printf("%s: %s", fn->params[p].name,
                   suru_type_to_string(fn->params[p].type));
        }
        printf(")");
        if (fn->ret_type != TYPE_NOTHING) {
            printf(" -> %s", suru_type_to_string(fn->ret_type));
        }
        printf("\n");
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
                    case IR_CALL: {
                        if (in->dest >= 0) printf("%%t%d = ", in->dest);
                        printf("call %s(", in->target ? in->target : "?");
                        for (int a = 0; a < in->n_args; a++) {
                            if (a) printf(", ");
                            printf("%%t%d", in->arg_temps[a]);
                        }
                        printf(")");
                        break;
                    }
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
                        if (in->a_temp >= 0) printf("ret %%t%d", in->a_temp);
                        else printf("ret");
                        break;
                }
                printf("\n");
            }
        }
        printf("\n");
    }
}
