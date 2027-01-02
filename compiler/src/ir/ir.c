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

void ir_set_source_file(IrModule *m, const char *file) {
    if (!m) return;
    free(m->source_file);
    m->source_file = xstrdup(file);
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

static IrGlobal *module_add_global(IrModule *m, const char *slot,
                                   const char *name, SuruType type,
                                   int mutable_) {
    if (m->n_globals >= m->cap_globals) {
        m->cap_globals = m->cap_globals ? m->cap_globals * 2 : 8;
        m->globals = (IrGlobal *)realloc(
            m->globals, (size_t)m->cap_globals * sizeof(IrGlobal));
    }
    IrGlobal *g = &m->globals[m->n_globals++];
    g->slot = xstrdup(slot);
    g->name = xstrdup(name);
    g->type = type;
    g->mutable_ = mutable_;
    return g;
}

static IrGlobal *module_find_global(IrModule *m, const char *slot) {
    for (int i = 0; i < m->n_globals; i++) {
        if (strcmp(m->globals[i].slot, slot) == 0) return &m->globals[i];
    }
    return NULL;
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

static int g_lower_line = 0;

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
    in->line = g_lower_line;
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
    int mutable_;        /* 1 => declared with vary (globals) */
    struct VarEntry *next;     /* scope stack link */
    struct VarEntry *all_next; /* all-entries link (for freeing) */
} VarEntry;

/*
 * Loop context for leave/skip lowering: while lowering a loop body we
 * know the condition block (skip target) and exit block (leave target).
 */
typedef struct LoopCtx {
    int cond_idx;
    int continue_idx; /* skip target: condition (while) or step (each) */
    int exit_idx;
    VarEntry *body_marker; /* body scope marker for leave/skip cleanup */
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
    int in_top_level;    /* 1 while lowering top-level statements */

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

static int block_terminated(LowerCtx *c) {
    IrBlock *b = cur_block(c);
    if (b->n_instrs == 0) return 0;
    IrOp op = b->instrs[b->n_instrs - 1].op;
    return op == IR_RET || op == IR_BR || op == IR_BR_COND ||
           op == IR_UNREACHABLE;
}

/* Emit a release for one collection slot. */
static void emit_release_slot(LowerCtx *c, VarEntry *e) {
    if (!e || !e->name || !suru_type_is_reference(e->type)) return;
    IrInstr *in = block_add_instr(cur_block(c));
    in->op = IR_COLLECTION_RELEASE;
    in->target = xstrdup(e->unique);
    in->a_type = e->type;
}

/* Release all slots in the current scope, then pop its marker. Skipped when
 * the block is already terminated (the terminator's path released them). */
static void leave_scope(LowerCtx *c) {
    int terminated = block_terminated(c);
    while (c->scope_top && c->scope_top->name != NULL) {
        if (!terminated) emit_release_slot(c, c->scope_top);
        c->scope_top = c->scope_top->next;
    }
    if (c->scope_top) c->scope_top = c->scope_top->next; /* pop marker */
}

/* Release every slot in every open scope (used before `ret`). */
static void release_all_scopes(LowerCtx *c) {
    if (block_terminated(c)) return;
    for (VarEntry *e = c->scope_top; e; e = e->next) {
        emit_release_slot(c, e);
    }
}

/* Release slots above a loop's scope marker (used by leave/skip). */
static void release_until_marker(LowerCtx *c, VarEntry *marker) {
    if (block_terminated(c)) return;
    for (VarEntry *e = c->scope_top; e && e != marker; e = e->next) {
        emit_release_slot(c, e);
    }
}

/* Release module-level globals (entry function end). */
static void release_globals(LowerCtx *c) {
    if (block_terminated(c)) return;
    for (VarEntry *e = c->global_vars; e; e = e->next) {
        emit_release_slot(c, e);
    }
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

/* Parameters use the raw parameter name as their slot so the backend's
 * argument initialization and loads reference the same alloca. */
static VarEntry *declare_param(LowerCtx *c, const char *name, SuruType type) {
    VarEntry *e = (VarEntry *)calloc(1, sizeof(VarEntry));
    e->name = xstrdup(name);
    e->unique = xstrdup(name);
    e->type = type;
    e->next = c->scope_top;
    c->scope_top = e;
    e->all_next = c->all_vars;
    c->all_vars = e;
    return e;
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
    const char *name = call->name;

    /* ---- length: List|Map -> Int ---- */
    if (strcmp(name, "length") == 0) {
        if (call->n_args != 1) { lerr(c, call->line, call->column, "length arity"); return bad; }
        Value a = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        int at = materialize(c, a);
        int t = new_temp(c);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = IR_LIST_LEN;
        in->dest = t;
        in->dest_type = TYPE_INT;
        in->a_temp = at;
        in->a_type = a.type;
        return val_temp(t, TYPE_INT);
    }

    /* ---- text join / text_of ---- */
    if (strcmp(name, "join") == 0) {
        Value acc = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        for (int i = 1; i < call->n_args; i++) {
            Value b = lower_expr(c, call->args[i]);
            if (c->fail) return bad;
            int at = materialize(c, acc);
            int bt = materialize(c, b);
            int t = new_temp(c);
            IrInstr *in = block_add_instr(cur_block(c));
            in->op = IR_TEXT_JOIN;
            in->dest = t;
            in->dest_type = TYPE_TEXT;
            in->a_temp = at; in->a_type = TYPE_TEXT;
            in->b_temp = bt; in->b_type = TYPE_TEXT;
            in->line = call->line;
            acc = val_temp(t, TYPE_TEXT);
        }
        return acc;
    }
    if (strcmp(name, "text_of") == 0) {
        Value a = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        int at = materialize(c, a);
        int t = new_temp(c);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = IR_TEXT_OF;
        in->dest = t;
        in->dest_type = TYPE_TEXT;
        in->a_temp = at;
        in->a_type = a.type;
        in->line = call->line;
        return val_temp(t, TYPE_TEXT);
    }

    /* ---- text.at / text.gather / text.read_text ---- */
    if (strcmp(name, "at") == 0) {
        if (call->n_args != 2) { lerr(c, call->line, call->column, "at arity"); return bad; }
        Value a = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        Value b = lower_expr(c, call->args[1]);
        if (c->fail) return bad;
        int at = materialize(c, a);
        int bt = materialize(c, b);
        int t = new_temp(c);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = IR_TEXT_AT;
        in->dest = t;
        in->dest_type = TYPE_TEXT;
        in->a_temp = at;
        in->a_type = a.type;
        in->b_temp = bt;
        in->b_type = b.type;
        in->line = call->line;
        return val_temp(t, TYPE_TEXT);
    }
    if (strcmp(name, "gather") == 0) {
        if (call->n_args != 1) { lerr(c, call->line, call->column, "gather arity"); return bad; }
        Value a = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        int at = materialize(c, a);
        int t = new_temp(c);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = IR_TEXT_GATHER;
        in->dest = t;
        in->dest_type = TYPE_TEXT;
        in->a_temp = at;
        in->a_type = a.type;
        in->line = call->line;
        return val_temp(t, TYPE_TEXT);
    }
    if (strcmp(name, "read_text") == 0) {
        if (call->n_args != 1) { lerr(c, call->line, call->column, "read_text arity"); return bad; }
        Value a = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        int at = materialize(c, a);
        int t = new_temp(c);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = IR_TEXT_READ;
        in->dest = t;
        in->dest_type = TYPE_TEXT;
        in->a_temp = at;
        in->a_type = a.type;
        in->line = call->line;
        return val_temp(t, TYPE_TEXT);
    }

    /* ---- sorted views ---- */
    if (strcmp(name, "sorted") == 0 || strcmp(name, "sorted_keys") == 0) {
        if (call->n_args != 1) {
            lerr(c, call->line, call->column, "%s arity", name);
            return bad;
        }
        Value a = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        int at = materialize(c, a);
        int t = new_temp(c);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = strcmp(name, "sorted") == 0 ? IR_SET_SORTED : IR_MAP_SORTED_KEYS;
        in->dest = t;
        SuruType elem = strcmp(name, "sorted") == 0
                            ? suru_type_element(a.type) : suru_type_key(a.type);
        in->dest_type = suru_type_list(elem);
        in->a_temp = at;
        in->a_type = a.type;
        in->line = call->line;
        return val_temp(t, in->dest_type);
    }

    /* ---- pure set algebra ---- */
    if (strcmp(name, "union") == 0 || strcmp(name, "intersection") == 0 ||
        strcmp(name, "difference") == 0) {
        if (call->n_args != 2) {
            lerr(c, call->line, call->column, "%s arity", name);
            return bad;
        }
        Value a = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        Value b = lower_expr(c, call->args[1]);
        if (c->fail) return bad;
        int at = materialize(c, a);
        int bt = materialize(c, b);
        int t = new_temp(c);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = strcmp(name, "union") == 0 ? IR_SET_UNION
               : strcmp(name, "intersection") == 0 ? IR_SET_INTERSECTION
                                                   : IR_SET_DIFFERENCE;
        in->dest = t;
        in->dest_type = a.type;
        in->a_temp = at;
        in->a_type = a.type;
        in->b_temp = bt;
        in->b_type = b.type;
        in->line = call->line;
        return val_temp(t, a.type);
    }

    /* ---- map get / contains ---- */
    if (strcmp(name, "get") == 0 || strcmp(name, "contains") == 0) {
        if (call->n_args != 2) { lerr(c, call->line, call->column, "%s arity", name); return bad; }
        Value m = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        Value k = lower_expr(c, call->args[1]);
        if (c->fail) return bad;
        int mt = materialize(c, m);
        int kt = materialize(c, k);
        int t = new_temp(c);
        IrInstr *in = block_add_instr(cur_block(c));
        if (strcmp(name, "contains") == 0) {
            in->op = suru_type_is_set(m.type) ? IR_SET_CONTAINS
                                              : IR_MAP_CONTAINS;
        } else {
            in->op = IR_MAP_GET;
        }
        in->dest = t;
        in->dest_type = (strcmp(name, "contains") == 0)
                            ? TYPE_BOOL : suru_type_value(m.type);
        in->a_temp = mt; in->a_type = m.type;
        in->b_temp = kt; in->b_type = k.type;
        in->line = call->line;
        return val_temp(t, in->dest_type);
    }

    /* ---- process/IO builtins (0.9) ---- */
    if (strcmp(name, "argument_count") == 0) {
        if (call->n_args != 0) {
            lerr(c, call->line, call->column, "argument_count arity");
            return bad;
        }
        int t = new_temp(c);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = IR_ARGS_COUNT;
        in->dest = t;
        in->dest_type = TYPE_INT;
        in->line = call->line;
        return val_temp(t, TYPE_INT);
    }
    if (strcmp(name, "argument") == 0) {
        if (call->n_args != 1) {
            lerr(c, call->line, call->column, "argument arity");
            return bad;
        }
        Value a = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        int at = materialize(c, a);
        int t = new_temp(c);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = IR_ARG;
        in->dest = t;
        in->dest_type = TYPE_TEXT;
        in->a_temp = at;
        in->a_type = a.type;
        in->line = call->line;
        return val_temp(t, TYPE_TEXT);
    }
    if (strcmp(name, "file_exists") == 0) {
        if (call->n_args != 1) {
            lerr(c, call->line, call->column, "file_exists arity");
            return bad;
        }
        Value a = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        int at = materialize(c, a);
        int t = new_temp(c);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = IR_FILE_EXISTS;
        in->dest = t;
        in->dest_type = TYPE_BOOL;
        in->a_temp = at;
        in->a_type = a.type;
        in->line = call->line;
        return val_temp(t, TYPE_BOOL);
    }
    if (strcmp(name, "char_code") == 0) {
        if (call->n_args != 1) {
            lerr(c, call->line, call->column, "char_code arity");
            return bad;
        }
        Value a = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        int at = materialize(c, a);
        int t = new_temp(c);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = IR_TEXT_CHAR_CODE;
        in->dest = t;
        in->dest_type = TYPE_INT;
        in->a_temp = at;
        in->a_type = a.type;
        in->line = call->line;
        return val_temp(t, TYPE_INT);
    }
    if (strcmp(name, "fail_with") == 0) {
        if (call->n_args != 2) {
            lerr(c, call->line, call->column, "fail_with arity");
            return bad;
        }
        Value a = lower_expr(c, call->args[0]);
        if (c->fail) return bad;
        Value b = lower_expr(c, call->args[1]);
        if (c->fail) return bad;
        int at = materialize(c, a);
        int bt = materialize(c, b);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = IR_FAIL_WITH;
        in->a_temp = at;
        in->a_type = a.type;
        in->b_temp = bt;
        in->b_type = b.type;
        in->line = call->line;
        return val_temp(-1, TYPE_NOTHING);
    }

    /* ---- mutation builtins (statement forms only) ---- */
    if (strcmp(name, "add") == 0 || strcmp(name, "discard") == 0) {
        AstNode *target_expr = call->n_args > 0 ? call->args[0] : NULL;
        VarEntry *slot = NULL;
        if (target_expr && target_expr->kind == AST_IDENT)
            slot = scope_lookup(c, target_expr->ident_name);
        if (!slot) {
            lerr(c, call->line, call->column,
                 "lowering: mutation requires a known variable target");
            return bad;
        }
        IrInstr *det = block_add_instr(cur_block(c));
        det->op = IR_COLLECTION_DETACH;
        det->target = xstrdup(slot->unique);
        det->a_type = slot->type;
        Value v = lower_expr(c, call->args[1]);
        if (c->fail) return bad;
        int vt = materialize(c, v);
        IrInstr *in = block_add_instr(cur_block(c));
        in->op = (strcmp(name, "add") == 0) ? IR_SET_ADD : IR_SET_DISCARD;
        in->target = xstrdup(slot->unique);
        in->a_type = slot->type;
        in->a_temp = vt;
        in->line = call->line;
        return val_temp(-1, TYPE_NOTHING);
    }

    if (strcmp(name, "append") == 0 || strcmp(name, "insert") == 0 ||
        strcmp(name, "replace") == 0 || strcmp(name, "remove") == 0) {
        AstNode *target_expr = call->n_args > 0 ? call->args[0] : NULL;
        VarEntry *slot = NULL;
        if (target_expr && target_expr->kind == AST_IDENT) {
            slot = scope_lookup(c, target_expr->ident_name);
        }
        if (!slot) {
            lerr(c, call->line, call->column,
                 "lowering: mutation requires a known variable target");
            return bad;
        }

        /* Evaluate the collection expression once (it is an identifier:
         * load it) and detach before touching storage. */
        {
            IrInstr *det = block_add_instr(cur_block(c));
            det->op = IR_COLLECTION_DETACH;
            det->target = xstrdup(slot->unique);
            det->a_type = slot->type;
        }

        int n_rest = call->n_args - 1;
        int *rest = NULL;
        if (n_rest > 0) rest = (int *)calloc((size_t)n_rest, sizeof(int));
        for (int i = 0; i < n_rest; i++) {
            Value v = lower_expr(c, call->args[i + 1]);
            if (c->fail) { free(rest); return bad; }
            rest[i] = materialize(c, v);
        }

        IrInstr *in = block_add_instr(cur_block(c));
        in->target = xstrdup(slot->unique);
        in->a_type = slot->type;
        in->line = call->line;

        if (strcmp(name, "append") == 0) {
            in->op = IR_LIST_APPEND;
            in->a_temp = rest[0];
            in->b_type = TYPE_NONE;
        } else if (suru_type_is_list(slot->type)) {
            in->op = (strcmp(name, "remove") == 0) ? IR_LIST_REMOVE
                                                  : IR_LIST_REPLACE;
            in->a_temp = rest[0];        /* index */
            in->b_temp = (n_rest > 1) ? rest[1] : -1; /* value */
            in->b_type = (n_rest > 1) ? suru_type_element(slot->type)
                                     : TYPE_NONE;
        } else {
            if (strcmp(name, "insert") == 0) in->op = IR_MAP_INSERT;
            else if (strcmp(name, "replace") == 0) in->op = IR_MAP_REPLACE;
            else in->op = IR_MAP_REMOVE;
            in->a_temp = rest[0];        /* key */
            in->b_temp = (n_rest > 1) ? rest[1] : -1; /* value */
            in->b_type = (n_rest > 1) ? suru_type_value(slot->type)
                                     : TYPE_NONE;
        }
        free(rest);
        return val_temp(-1, TYPE_NOTHING);
    }

    /* ---- ordinary function call ---- */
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
            if (e->global) {
                int t = new_temp(c);
                IrInstr *in = block_add_instr(cur_block(c));
                in->op = IR_GLOBAL_LOAD;
                in->dest = t;
                in->dest_type = e->type;
                in->target = xstrdup(e->unique);
                in->a_type = e->type;
                in->line = expr->line;
                return val_temp(t, e->type);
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

        case AST_SET_LIT: {
            int n = expr->n_args;
            int *vals = NULL;
            SuruType elem = TYPE_ERROR;
            if (n > 0) vals = (int *)calloc((size_t)n, sizeof(int));
            for (int i = 0; i < n; i++) {
                Value v = lower_expr(c, expr->args[i]);
                if (c->fail) { free(vals); return bad; }
                if (i == 0) elem = v.type;
                vals[i] = materialize(c, v);
            }
            int t = new_temp(c);
            IrInstr *in = block_add_instr(cur_block(c));
            in->op = IR_SET_MAKE;
            in->dest = t;
            in->dest_type = suru_type_set(elem);
            in->arg_temps = vals;
            in->n_args = n;
            in->a_type = elem;
            in->line = expr->line;
            return val_temp(t, in->dest_type);
        }

        case AST_MAP_LIT: {
            int n = expr->n_args; /* entries */
            int *vals = NULL;
            SuruType kt = TYPE_ERROR, vt = TYPE_ERROR;
            if (n > 0) vals = (int *)calloc((size_t)n * 2, sizeof(int));
            for (int i = 0; i < n; i++) {
                AstNode *entry = expr->args[i];
                Value k = lower_expr(c, entry->lhs);
                if (c->fail) { free(vals); return bad; }
                if (i == 0) kt = k.type;
                vals[i * 2] = materialize(c, k);
                Value v = lower_expr(c, entry->rhs);
                if (c->fail) { free(vals); return bad; }
                if (i == 0) vt = v.type;
                vals[i * 2 + 1] = materialize(c, v);
            }
            int t = new_temp(c);
            IrInstr *in = block_add_instr(cur_block(c));
            in->op = IR_MAP_MAKE;
            in->dest = t;
            in->dest_type = suru_type_map(kt, vt);
            in->arg_temps = vals;
            in->n_args = n * 2;
            in->a_type = kt;
            in->b_type = vt;
            in->line = expr->line;
            return val_temp(t, in->dest_type);
        }

        case AST_EMPTY_COLLECTION: {
            int t = new_temp(c);
            IrInstr *in = block_add_instr(cur_block(c));
            in->dest = t;
            in->dest_type = expr->collection_type;
            if (suru_type_is_map(expr->collection_type)) {
                in->op = IR_MAP_MAKE;
                in->a_type = suru_type_key(expr->collection_type);
                in->b_type = suru_type_value(expr->collection_type);
            } else if (suru_type_is_set(expr->collection_type)) {
                in->op = IR_SET_MAKE;
                in->a_type = suru_type_element(expr->collection_type);
            } else {
                in->op = IR_LIST_MAKE;
                in->a_type = suru_type_element(expr->collection_type);
            }
            in->line = expr->line;
            return val_temp(t, in->dest_type);
        }

        case AST_LIST_LIT: {
            int n = expr->n_args;
            int *elem_temps = NULL;
            SuruType elem = TYPE_ERROR;
            if (n > 0) elem_temps = (int *)calloc((size_t)n, sizeof(int));
            for (int i = 0; i < n; i++) {
                Value v = lower_expr(c, expr->args[i]);
                if (c->fail) { free(elem_temps); return bad; }
                if (i == 0) elem = v.type;
                elem_temps[i] = materialize(c, v);
            }
            int t = new_temp(c);
            IrInstr *in = block_add_instr(cur_block(c));
            in->op = IR_LIST_MAKE;
            in->dest = t;
            in->dest_type = suru_type_list(elem);
            in->arg_temps = elem_temps;
            in->n_args = n;
            in->a_type = elem;
            in->line = expr->line;
            return val_temp(t, in->dest_type);
        }

        case AST_LIST_INDEX: {
            Value coll = lower_expr(c, expr->lhs);
            if (c->fail) return bad;
            Value idx = lower_expr(c, expr->rhs);
            if (c->fail) return bad;
            int ct = materialize(c, coll);
            int it = materialize(c, idx);
            int t = new_temp(c);
            IrInstr *in = block_add_instr(cur_block(c));
            in->op = IR_LIST_AT;
            in->dest = t;
            in->dest_type = suru_type_element(coll.type);
            in->a_temp = ct; in->a_type = coll.type;
            in->b_temp = it; in->b_type = idx.type;
            in->line = expr->line;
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

static void emit_global_init(LowerCtx *c, const char *slot, Value v, SuruType ty) {
    int t = materialize(c, v);
    IrInstr *in = block_add_instr(cur_block(c));
    in->op = IR_GLOBAL_INIT;
    in->a_temp = t;
    in->a_type = ty;
    in->target = xstrdup(slot);
}

static void emit_global_store(LowerCtx *c, const char *slot, Value v, SuruType ty) {
    int t = materialize(c, v);
    IrInstr *in = block_add_instr(cur_block(c));
    in->op = IR_GLOBAL_STORE;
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

            /* If the arm body already terminated (ret/br/leave), don't
             * emit a dead branch to the merge block. */
            IrBlock *ab = &c->fn->blocks[c->block_idx];
            if (ab->n_instrs == 0 ||
                (ab->instrs[ab->n_instrs - 1].op != IR_RET &&
                 ab->instrs[ab->n_instrs - 1].op != IR_BR &&
                 ab->instrs[ab->n_instrs - 1].op != IR_BR_COND &&
                 ab->instrs[ab->n_instrs - 1].op != IR_UNREACHABLE)) {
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
            if (ab->n_instrs == 0 ||
                (ab->instrs[ab->n_instrs - 1].op != IR_RET &&
                 ab->instrs[ab->n_instrs - 1].op != IR_BR &&
                 ab->instrs[ab->n_instrs - 1].op != IR_BR_COND &&
                 ab->instrs[ab->n_instrs - 1].op != IR_UNREACHABLE)) {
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
     * A loop scope wraps the whole construct for leave/skip cleanup.
     */
    enter_scope(c);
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
    lc.continue_idx = cond_idx; /* repeat while: skip re-tests condition */
    lc.exit_idx = exit_idx;
    lc.body_marker = c->scope_top; /* body scope boundary */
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
    leave_scope(c); /* release loop-scope slots */
}

/*
 * repeat each name in xs
 *   preheader: list = eval(xs); len = list.len(list); index = 0; br cond
 *   cond:      i = load index; c = i lt len; brc c, body, exit
 *   body:      elem = list.at(list, i); name = elem; stmts; br step
 *   step:      i = load index; n = i plus 1; store index, n; br cond
 *   exit:
 * The collection and length are evaluated once. `skip` targets step, so the
 * index advances before the condition is re-tested.
 */
static void lower_each(LowerCtx *c, const AstNode *each) {
    enter_scope(c);
    char cond_label[64], body_label[64], step_label[64], exit_label[64];
    make_label(c, cond_label, sizeof(cond_label), "each_cond");
    make_label(c, body_label, sizeof(body_label), "each_body");
    make_label(c, step_label, sizeof(step_label), "each_step");
    make_label(c, exit_label, sizeof(exit_label), "each_exit");

    int cond_idx = find_or_new_block_idx(c->fn, cond_label);
    int body_idx = find_or_new_block_idx(c->fn, body_label);
    int step_idx = find_or_new_block_idx(c->fn, step_label);
    int exit_idx = find_or_new_block_idx(c->fn, exit_label);

    /* Snapshot: the collection expression is evaluated once, stored in a
     * hidden slot, and retained for the whole loop. Mutation of the source
     * binding during the loop detaches it (copy-on-write), so the snapshot
     * is unaffected. */
    Value coll = lower_expr(c, each->expr);
    if (c->fail) return;
    int list_t = materialize(c, coll);

    VarEntry *snap_var = declare_var(c, "$each_snapshot", coll.type, 0);
    {
        IrInstr *st = block_add_instr(cur_block(c));
        st->op = IR_STORE;
        st->target = xstrdup(snap_var->unique);
        st->a_temp = list_t;
        st->a_type = coll.type;
    }

    int is_text = suru_type_kind(coll.type) == SURU_TYPE_TEXT;
    SuruType limit_ty = TYPE_INT;
    SuruType elem_ty = is_text
                           ? TYPE_TEXT
                           : (suru_type_is_map(coll.type)
                                  ? suru_type_key(coll.type)
                                  : suru_type_element(coll.type));
    /* The loop variable lives in the loop scope (not the body scope) so that
     * every exit path — normal completion, `leave`, and `skip` — releases it
     * exactly once when the loop scope is left. */
    VarEntry *iter = declare_var(c, each->name, elem_ty, 0);

    /* Limit is taken from a fresh snapshot load: the store above consumed
     * the original temp's ownership, and length releases its operand. */
    int snap_len_t = new_temp(c);
    IrInstr *sl0 = block_add_instr(cur_block(c));
    sl0->op = IR_LOAD;
    sl0->dest = snap_len_t;
    sl0->dest_type = coll.type;
    sl0->target = xstrdup(snap_var->unique);
    sl0->a_var = snap_var->unique;
    sl0->a_type = coll.type;

    int len_t = new_temp(c);
    IrInstr *len_in = block_add_instr(cur_block(c));
    len_in->op = is_text ? IR_TEXT_BYTE_LEN : IR_LIST_LEN;
    len_in->dest = len_t;
    len_in->dest_type = limit_ty;
    len_in->a_temp = snap_len_t;
    len_in->a_type = coll.type;

    /* hidden index slot */
    VarEntry *idx_var = declare_var(c, "$each_index", TYPE_INT, 0);
    {
        int zero_t = new_temp(c);
        IrInstr *z = block_add_instr(cur_block(c));
        z->op = IR_CONST_I64;
        z->dest = zero_t;
        z->dest_type = TYPE_INT;
        z->a_int = 0;
        IrInstr *st = block_add_instr(cur_block(c));
        st->op = IR_STORE;
        st->target = xstrdup(idx_var->unique);
        st->a_temp = zero_t;
        st->a_type = TYPE_INT;
    }

    /* preheader -> condition */
    {
        IrInstr *br = block_add_instr(cur_block(c));
        br->op = IR_BR;
        br->target = xstrdup(cond_label);
    }

    /* condition */
    c->block_idx = cond_idx;
    int i_t = new_temp(c);
    IrInstr *li = block_add_instr(cur_block(c));
    li->op = IR_LOAD;
    li->dest = i_t;
    li->dest_type = TYPE_INT;
    li->target = xstrdup(idx_var->unique);
    li->a_var = idx_var->unique;
    li->a_type = TYPE_INT;

    int cmp_t = new_temp(c);
    IrInstr *cmp = block_add_instr(cur_block(c));
    cmp->op = IR_BINOP;
    cmp->dest = cmp_t;
    cmp->dest_type = TYPE_BOOL;
    cmp->binop = OP_BELOW;
    cmp->a_temp = i_t; cmp->a_type = TYPE_INT;
    cmp->b_temp = len_t; cmp->b_type = TYPE_INT;

    {
        IrInstr *brc = block_add_instr(cur_block(c));
        brc->op = IR_BR_COND;
        brc->a_temp = cmp_t;
        brc->a_type = TYPE_BOOL;
        brc->target = xstrdup(body_label);
        brc->target2 = xstrdup(exit_label);
    }

    /* body */
    c->block_idx = body_idx;
    enter_scope(c);
    {
        int i2_t = new_temp(c);
        IrInstr *li2 = block_add_instr(cur_block(c));
        li2->op = IR_LOAD;
        li2->dest = i2_t;
        li2->dest_type = TYPE_INT;
        li2->target = xstrdup(idx_var->unique);
        li2->a_var = idx_var->unique;
        li2->a_type = TYPE_INT;

        int snap_t = new_temp(c);
        IrInstr *sl = block_add_instr(cur_block(c));
        sl->op = IR_LOAD;
        sl->dest = snap_t;
        sl->dest_type = coll.type;
        sl->target = xstrdup(snap_var->unique);
        sl->a_var = snap_var->unique;
        sl->a_type = coll.type;

        int elem_t = new_temp(c);
        IrInstr *at = block_add_instr(cur_block(c));
        at->op = is_text ? IR_TEXT_CHAR_AT_BYTE
               : suru_type_is_map(coll.type) ? IR_MAP_KEY_AT
               : suru_type_is_set(coll.type) ? IR_SET_AT
                                             : IR_LIST_AT;
        at->dest = elem_t;
        at->dest_type = elem_ty;
        at->a_temp = snap_t; at->a_type = coll.type;
        at->b_temp = i2_t; at->b_type = TYPE_INT;
        at->line = each->line;

        IrInstr *st = block_add_instr(cur_block(c));
        st->op = IR_STORE;
        st->target = xstrdup(iter->unique);
        st->a_temp = elem_t;
        st->a_type = elem_ty;

        LoopCtx lc;
        lc.cond_idx = cond_idx;
        lc.continue_idx = step_idx;
        lc.exit_idx = exit_idx;
        lc.body_marker = c->scope_top; /* body scope boundary */
        lc.parent = c->loop;
        c->loop = &lc;

        lower_stmts(c, each->body, each->n_body);

        c->loop = lc.parent;
    }
    leave_scope(c);
    if (c->fail) return;

    /* body -> step unless terminated */
    {
        IrBlock *ab = &c->fn->blocks[c->block_idx];
        int terminated = 0;
        if (ab->n_instrs > 0) {
            IrOp last = ab->instrs[ab->n_instrs - 1].op;
            terminated = (last == IR_RET || last == IR_BR || last == IR_BR_COND);
        }
        if (!terminated) {
            IrInstr *br = block_add_instr(cur_block(c));
            br->op = IR_BR;
            br->target = xstrdup(step_label);
        }
    }

    /* step: index = index plus 1; br cond */
    c->block_idx = step_idx;
    {
        int cur_t = new_temp(c);
        IrInstr *ld = block_add_instr(cur_block(c));
        ld->op = IR_LOAD;
        ld->dest = cur_t;
        ld->dest_type = TYPE_INT;
        ld->target = xstrdup(idx_var->unique);
        ld->a_var = idx_var->unique;
        ld->a_type = TYPE_INT;

        int one_t = new_temp(c);
        IrInstr *one = block_add_instr(cur_block(c));
        one->op = IR_CONST_I64;
        one->dest = one_t;
        one->dest_type = TYPE_INT;
        one->a_int = 1;

        int snap_step_t = is_text ? new_temp(c) : -1;
        if (is_text) {
            IrInstr *sls = block_add_instr(cur_block(c));
            sls->op = IR_LOAD;
            sls->dest = snap_step_t;
            sls->dest_type = coll.type;
            sls->target = xstrdup(snap_var->unique);
            sls->a_var = snap_var->unique;
            sls->a_type = coll.type;
        }

        int sum_t = new_temp(c);
        IrInstr *add = block_add_instr(cur_block(c));
        add->op = is_text ? IR_TEXT_ADVANCE : IR_BINOP;
        add->dest = sum_t;
        add->dest_type = TYPE_INT;
        add->binop = OP_PLUS;
        add->a_temp = is_text ? snap_step_t : cur_t;
        add->a_type = is_text ? coll.type : TYPE_INT;
        add->b_temp = is_text ? cur_t : one_t;
        add->b_type = TYPE_INT;

        IrInstr *st = block_add_instr(cur_block(c));
        st->op = IR_STORE;
        st->target = xstrdup(idx_var->unique);
        st->a_temp = sum_t;
        st->a_type = TYPE_INT;

        IrInstr *br = block_add_instr(cur_block(c));
        br->op = IR_BR;
        br->target = xstrdup(cond_label);
    }

    c->block_idx = exit_idx;
    /* Release the loop's own slots (snapshot, index, loop variable) on the
     * exit path. leave_scope would emit them here too, but it is called
     * after later statements have been emitted into the exit block, so the
     * releases must be appended now to keep them first on every exit path. */
    leave_scope(c);
}

static void lower_stmt(LowerCtx *c, const AstNode *stmt) {
    if (c->fail) return;
    g_lower_line = stmt->line;
    switch (stmt->kind) {
        case AST_VAR_DECL: {
            Value v = lower_expr(c, stmt->init);
            if (c->fail) return;
            /* Global if declared at module top level; callers set
             * c->in_top_level for the entry function scan. */
            VarEntry *e = declare_var(c, stmt->name, v.type,
                                      c->in_top_level ? 1 : 0);
            if (e->global) {
                e->mutable_ = stmt->mutable_;
                if (!module_find_global(c->module, e->unique)) {
                    module_add_global(c->module, e->unique, stmt->name, v.type,
                                      stmt->mutable_);
                }
                emit_global_init(c, e->unique, v, v.type);
            } else {
                emit_store(c, e->unique, v, v.type);
            }
            break;
        }
        case AST_ASSIGN: {
            VarEntry *e = scope_lookup(c, stmt->target);
            if (!e) {
                lerr(c, stmt->line, stmt->column,
                     "lowering: assignment to unknown variable '%s'", stmt->target);
                return;
            }
            if (e->global && !e->mutable_) {
                lerr(c, stmt->line, stmt->column,
                     "cannot assign to immutable global '%s'", stmt->target);
                return;
            }
            Value v = lower_expr(c, stmt->expr);
            if (c->fail) return;
            if (e->global) emit_global_store(c, e->unique, v, e->type);
            else emit_store(c, e->unique, v, e->type);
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
            /* Lower the value FIRST (its instructions must precede ret). */
            int temp = -1;
            SuruType ty = TYPE_NOTHING;
            if (stmt->expr) {
                Value v = lower_expr(c, stmt->expr);
                if (c->fail) return;
                temp = materialize(c, v);
                ty = v.type;
            }
            release_all_scopes(c);
            IrInstr *ret = block_add_instr(cur_block(c));
            ret->op = IR_RET;
            ret->a_temp = temp;
            ret->a_type = ty;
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
        case AST_EACH: {
            lower_each(c, stmt);
            break;
        }
        case AST_LEAVE: {
            if (!c->loop) {
                lerr(c, stmt->line, stmt->column,
                     "lowering: 'leave repeat' outside a loop");
                return;
            }
            release_until_marker(c, c->loop->body_marker);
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
            release_until_marker(c, c->loop->body_marker);
            IrInstr *br = block_add_instr(cur_block(c));
            br->op = IR_BR;
            char tmp[32];
            snprintf(tmp, sizeof(tmp), "%s",
                     c->fn->blocks[c->loop->continue_idx].label);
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
        if (block_terminated(c)) break; /* remaining statements unreachable */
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

    /* The entry function (top-level statements) is lowered FIRST so it can
     * create the shared module-level variable table with real types, which
     * the declared functions then resolve against. */

    LowerCtx entry_ctx;
    memset(&entry_ctx, 0, sizeof(entry_ctx));
    entry_ctx.module = m;
    entry_ctx.next_temp = 0;
    entry_ctx.next_block = 1;
    entry_ctx.next_var = 0;
    /* global_vars starts NULL; entry lowering creates real entries. */
    entry_ctx.global_vars = NULL;
    entry_ctx.in_top_level = 1;
    entry_ctx.cur_ret = TYPE_NOTHING;

    IrFunction *entry = module_add_function(m, "_suru_entry");
    entry->ret_type = TYPE_NOTHING;
    entry_ctx.fn = entry;
    entry_ctx.block_idx = 0;
    fn_add_block(entry, "entry");
    enter_scope(&entry_ctx);

    /* Lower top-level statements; this creates the shared global table
     * (declare_var with global=1 while in_top_level). */
    lower_stmts(&entry_ctx, program->body, program->n_body);

    /* Terminate every entry block: release live scopes and module globals
     * on paths that fall through, then return. Paths already ended by
     * `ret` released their slots in the give lowering. */
    for (int b = 0; b < entry->n_blocks; b++) {
        IrBlock *blk = &entry->blocks[b];
        IrInstr *last = blk->n_instrs ? &blk->instrs[blk->n_instrs - 1] : NULL;
        if (!last || (last->op != IR_RET && last->op != IR_BR &&
                      last->op != IR_BR_COND &&
                      last->op != IR_UNREACHABLE)) {
            entry_ctx.block_idx = b;
            release_all_scopes(&entry_ctx);
            release_globals(&entry_ctx);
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
            declare_param(&ctx, fn_node->params[p]->name,
                          fn_node->params[p]->param_type);
        }

        g_lower_line = fn_node->line;
        lower_stmts(&ctx, fn_node->body, fn_node->n_body);

        if (!ctx.fail) {
            IrBlock *cb = cur_block(&ctx);
            IrInstr *last = cb->n_instrs > 0 ? &cb->instrs[cb->n_instrs - 1] : NULL;
            if (!last || (last->op != IR_RET && last->op != IR_BR &&
                          last->op != IR_BR_COND &&
                          last->op != IR_UNREACHABLE)) {
                release_all_scopes(&ctx);
                IrInstr *term = block_add_instr(cb);
                if (fn_node->ret_type == TYPE_NOTHING) {
                    term->op = IR_RET;
                    term->a_type = TYPE_NOTHING;
                } else {
                    /* Falling off the end of a value-returning function is
                     * a semantic error; the IR marks the path unreachable. */
                    term->op = IR_UNREACHABLE;
                }
            }
        }

        for (int b = 0; b < fn->n_blocks; b++) {
            IrBlock *blk = &fn->blocks[b];
            IrInstr *last = blk->n_instrs ? &blk->instrs[blk->n_instrs - 1] : NULL;
            if (!last || (last->op != IR_RET && last->op != IR_BR &&
                          last->op != IR_BR_COND &&
                          last->op != IR_UNREACHABLE)) {
                ctx.block_idx = b;
                release_all_scopes(&ctx);
                IrInstr *term = block_add_instr(blk);
                if (fn_node->ret_type == TYPE_NOTHING) {
                    term->op = IR_RET;
                    term->a_type = TYPE_NOTHING;
                } else {
                    term->op = IR_UNREACHABLE;
                }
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
    for (int i = 0; i < m->n_globals; i++) {
        free(m->globals[i].slot);
        free(m->globals[i].name);
    }
    free(m->globals);
    free(m->source_file);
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

/* Return an allocated error message, or NULL when the temp use is valid.
 * Checks: defined, same-block order, cross-block dominance, and type. */
static char *verify_temp_use(int temp, SuruType expected,
                             const SuruType *temp_types,
                             const int *def_block, const int *def_idx,
                             const char *dom, const char *reachable,
                             int n_blocks, int ntemps,
                             int use_block, int use_k) {
    if (temp < 0) return NULL;
    if (temp >= ntemps || def_block[temp] == -1) {
        char *msg = (char *)malloc(64);
        snprintf(msg, 64, "use of undefined temporary %%t%d", temp);
        return msg;
    }
    int db = def_block[temp], di = def_idx[temp];
    if (db == use_block) {
        if (di >= use_k) {
            char *msg = (char *)malloc(64);
            snprintf(msg, 64, "temporary %%t%d used before its definition", temp);
            return msg;
        }
    } else if (!reachable[use_block]) {
        char *msg = (char *)malloc(96);
        snprintf(msg, 96, "cross-block use of %%t%d in unreachable block", temp);
        return msg;
    } else if (!dom[(size_t)use_block * (size_t)n_blocks + (size_t)db]) {
        char *msg = (char *)malloc(96);
        snprintf(msg, 96, "use of %%t%d is not dominated by its definition", temp);
        return msg;
    }
    if (expected != TYPE_NONE && temp_types[temp] != TYPE_NONE &&
        temp_types[temp] != expected) {
        char *msg = (char *)malloc(160);
        snprintf(msg, 160, "operand %%t%d has type %s but is used as %s",
                 temp, suru_type_to_string(temp_types[temp]),
                 suru_type_to_string(expected));
        return msg;
    }
    return NULL;
}

static char *g_last_verify_detail = NULL;

const char *ir_last_verify_detail(void) {
    return g_last_verify_detail;
}

int ir_verify(const IrModule *m, char **err_out) {
    if (err_out) *err_out = NULL;
    free(g_last_verify_detail);
    g_last_verify_detail = NULL;
    if (!m) return fail_v(err_out, "null IR module");

    for (int fi = 0; fi < m->n_functions; fi++) {
        const IrFunction *fn = &m->functions[fi];
        int has_entry = 0;
        int entry_idx = -1;
        int max_temp = -1;

        /* ---- structural pass: terminators, entry, max temp ---- */
        for (int bi = 0; bi < fn->n_blocks; bi++) {
            const IrBlock *blk = &fn->blocks[bi];
            if (strcmp(blk->label, "entry") == 0) { has_entry = 1; entry_idx = bi; }

            int n_term = 0;
            for (int k = 0; k < blk->n_instrs; k++) {
                IrOp op = blk->instrs[k].op;
                int is_term = (op == IR_BR || op == IR_BR_COND ||
                               op == IR_RET || op == IR_UNREACHABLE);
                if (is_term) n_term++;
                if (is_term && k != blk->n_instrs - 1)
                    return fail_v(err_out, "terminator not last in block");
                if (blk->instrs[k].dest > max_temp)
                    max_temp = blk->instrs[k].dest;
            }
            if (n_term != 1)
                return fail_v(err_out, "block must end with exactly one terminator");
        }
        if (!has_entry) return fail_v(err_out, "function has no entry block");

        int ntemps = max_temp + 1;
        if (ntemps < 1) ntemps = 1;
        SuruType *temp_types = (SuruType *)calloc((size_t)ntemps, sizeof(SuruType));
        int *def_block = (int *)malloc((size_t)ntemps * sizeof(int));
        int *def_idx   = (int *)malloc((size_t)ntemps * sizeof(int));
        for (int i = 0; i < ntemps; i++) { def_block[i] = -1; def_idx[i] = -1; }

        /* ---- record definitions (SSA uniqueness) ---- */
        for (int bi = 0; bi < fn->n_blocks; bi++) {
            const IrBlock *blk = &fn->blocks[bi];
            for (int k = 0; k < blk->n_instrs; k++) {
                const IrInstr *in = &blk->instrs[k];
                if (in->dest < 0) continue;
                if (in->dest >= ntemps) {
                    free(temp_types); free(def_block); free(def_idx);
                    return fail_v(err_out, "temporary index out of range");
                }
                if (def_block[in->dest] != -1) {
                    free(temp_types); free(def_block); free(def_idx);
                    return fail_v(err_out, "temporary is defined more than once");
                }
                def_block[in->dest] = bi;
                def_idx[in->dest] = k;
                temp_types[in->dest] = in->dest_type;
            }
        }

        /* ---- CFG + dominators (for cross-block use checking) ---- */
        int n = fn->n_blocks;
        char *reachable = (char *)calloc((size_t)n, 1);
        char *pred = (char *)calloc((size_t)n * (size_t)n, 1);
        char *dom  = (char *)calloc((size_t)n * (size_t)n, 1);

        for (int bi = 0; bi < n; bi++) {
            const IrBlock *blk = &fn->blocks[bi];
            if (blk->n_instrs == 0) continue;
            const IrInstr *last = &blk->instrs[blk->n_instrs - 1];
            const char *targets[2] = { NULL, NULL };
            int nt = 0;
            if (last->op == IR_BR) { targets[nt++] = last->target; }
            else if (last->op == IR_BR_COND) {
                targets[nt++] = last->target; targets[nt++] = last->target2;
            }
            for (int t = 0; t < nt; t++) {
                if (!targets[t]) continue;
                int ti = -1;
                for (int j = 0; j < n; j++) {
                    if (strcmp(fn->blocks[j].label, targets[t]) == 0) { ti = j; break; }
                }
                if (ti >= 0) pred[(size_t)ti * (size_t)n + (size_t)bi] = 1;
            }
        }
        /* reachability BFS from entry over predecessor-derived successors */
        reachable[entry_idx] = 1;
        int changed = 1;
        while (changed) {
            changed = 0;
            for (int b = 0; b < n; b++) {
                for (int from = 0; from < n; from++) {
                    if (pred[(size_t)b * (size_t)n + (size_t)from] && reachable[from] &&
                        !reachable[b]) {
                        reachable[b] = 1;
                        changed = 1;
                    }
                }
            }
        }
        /* dominator initialization */
        for (int b = 0; b < n; b++) {
            if (!reachable[b]) continue;
            if (b == entry_idx) {
                dom[(size_t)b * (size_t)n + (size_t)b] = 1;
            } else {
                for (int j = 0; j < n; j++) dom[(size_t)b * (size_t)n + (size_t)j] = reachable[j];
            }
        }
        changed = 1;
        while (changed) {
            changed = 0;
            for (int b = 0; b < n; b++) {
                if (!reachable[b] || b == entry_idx) continue;
                for (int j = 0; j < n; j++) {
                    if (!dom[(size_t)b * (size_t)n + (size_t)j]) continue;
                    if (j == b) continue;
                    int keep = 1;
                    int any_pred = 0;
                    for (int pr = 0; pr < n; pr++) {
                        if (!pred[(size_t)b * (size_t)n + (size_t)pr]) continue;
                        any_pred = 1;
                        if (reachable[pr] && !dom[(size_t)pr * (size_t)n + (size_t)j]) {
                            keep = 0;
                            break;
                        }
                    }
                    if (!any_pred || !keep) {
                        dom[(size_t)b * (size_t)n + (size_t)j] = 0;
                        changed = 1;
                    }
                }
            }
        }

        /* ---- per-instruction checks ---- */
        for (int bi = 0; bi < n; bi++) {
            const IrBlock *blk = &fn->blocks[bi];
            for (int k = 0; k < blk->n_instrs; k++) {
                const IrInstr *in = &blk->instrs[k];

                /* Validate every temp operand: defined, ordered,
                 * dominated, and type-consistent. For mutation ops the
                 * a_type field describes the *target collection*, while
                 * a_temp carries an element/index/key, so the expected
                 * operand type is derived per opcode. */
                {
                    SuruType a_expected = in->a_type;
                    switch (in->op) {
                        case IR_LIST_APPEND:
                            a_expected = suru_type_element(in->a_type);
                            break;
                        case IR_LIST_REPLACE:
                        case IR_LIST_REMOVE:
                            a_expected = TYPE_INT;
                            break;
                        case IR_MAP_INSERT:
                        case IR_MAP_REPLACE:
                        case IR_MAP_REMOVE:
                            a_expected = suru_type_key(in->a_type);
                            break;
                        case IR_SET_ADD:
                        case IR_SET_DISCARD:
                            a_expected = suru_type_element(in->a_type);
                            break;
                        default:
                            break;
                    }
                    char *uerr = verify_temp_use(
                        in->a_temp, a_expected, temp_types, def_block,
                        def_idx, dom, reachable, n, ntemps, bi, k);
                    if (!uerr) uerr = verify_temp_use(
                        in->b_temp, in->b_type, temp_types, def_block,
                        def_idx, dom, reachable, n, ntemps, bi, k);
                    /* list.make args share the element type; call args are
                     * typed by the callee signature check below. */
                    SuruType arg_expected =
                        (in->op == IR_LIST_MAKE) ? in->a_type : TYPE_NONE;
                    for (int a = 0; !uerr && a < in->n_args; a++) {
                        uerr = verify_temp_use(
                            in->arg_temps[a], arg_expected, temp_types,
                            def_block, def_idx, dom, reachable, n, ntemps, bi, k);
                    }
                    if (uerr) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        if (err_out) *err_out = uerr; else free(uerr);
                        return 0;
                    }
                }

                if (in->op == IR_BINOP) {
                    SuruOp o = in->binop;
                    if (o == OP_AND || o == OP_OR) {
                        if (in->a_type != TYPE_BOOL || in->b_type != TYPE_BOOL) {
                            free(temp_types); free(def_block); free(def_idx);
                            free(reachable); free(pred); free(dom);
                            return fail_v(err_out, "logical op requires Bool operands");
                        }
                    } else if (o == OP_IS || o == OP_DIFFERS_FROM) {
                        if (in->a_type != in->b_type) {
                            free(temp_types); free(def_block); free(def_idx);
                            free(reachable); free(pred); free(dom);
                            return fail_v(err_out, "equality requires same operand types");
                        }

                    } else {
                        if (in->a_type != TYPE_INT || in->b_type != TYPE_INT) {
                            free(temp_types); free(def_block); free(def_idx);
                            free(reachable); free(pred); free(dom);
                            return fail_v(err_out, "arithmetic/comparison requires Int operands");
                        }
                    }
                }
                if (in->op == IR_UNOP) {
                    if (in->unop == OP_NOT && in->a_type != TYPE_BOOL) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "'not' requires Bool operand");
                    }
                    if (in->unop == OP_MINUS && in->a_type != TYPE_INT) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "unary minus requires Int operand");
                    }
                }

                if (in->op == IR_LIST_MAKE) {
                    if (!suru_type_is_list(in->dest_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "list construction needs a list result type");
                    }
                    SuruType elem = suru_type_element(in->dest_type);
                    if (in->a_type != elem) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "list element type inconsistent");
                    }
                    for (int a = 0; a < in->n_args; a++) {
                        int t = in->arg_temps[a];
                        if (temp_types[t] != TYPE_NONE && temp_types[t] != elem) {
                            free(temp_types); free(def_block); free(def_idx);
                            free(reachable); free(pred); free(dom);
                            return fail_v(err_out, "list element has wrong type");
                        }
                    }
                }
                if (in->op == IR_LIST_AT) {
                    if (!suru_type_is_list(in->a_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "indexing requires a list operand");
                    }
                    if (in->b_type != TYPE_INT) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "list index must be Int");
                    }
                    if (in->dest_type != suru_type_element(in->a_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "list index result type mismatch");
                    }
                }
                if (in->op == IR_MAP_MAKE) {
                    if (!suru_type_is_map(in->dest_type) ||
                        in->a_type != suru_type_key(in->dest_type) ||
                        in->b_type != suru_type_value(in->dest_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "map.make key/value type mismatch");
                    }
                    if (in->n_args % 2 != 0) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "map.make requires key/value pairs");
                    }
                }
                if (in->op == IR_MAP_GET || in->op == IR_MAP_CONTAINS) {
                    if (!suru_type_is_map(in->a_type) ||
                        in->b_type != suru_type_key(in->a_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "map lookup type mismatch");
                    }
                    if (in->op == IR_MAP_GET &&
                        in->dest_type != suru_type_value(in->a_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "map.get result type mismatch");
                    }
                    if (in->op == IR_MAP_CONTAINS &&
                        in->dest_type != TYPE_BOOL) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "map.contains yields Bool");
                    }
                }
                if (in->op == IR_LIST_APPEND || in->op == IR_LIST_REPLACE ||
                    in->op == IR_LIST_REMOVE) {
                    if (!suru_type_is_list(in->a_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "list mutation requires a List target");
                    }
                    SuruType elem = suru_type_element(in->a_type);
                    if (in->op == IR_LIST_APPEND && in->a_type == elem) {
                        /* unreachable, keeps elem used */ ;
                    }
                    if (in->op == IR_LIST_APPEND &&
                        temp_types[in->a_temp] != TYPE_NONE &&
                        temp_types[in->a_temp] != elem) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "appended element type mismatch");
                    }
                }
                if (in->op == IR_MAP_INSERT || in->op == IR_MAP_REPLACE ||
                    in->op == IR_MAP_REMOVE) {
                    if (!suru_type_is_map(in->a_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "map mutation requires a Map target");
                    }
                }
                if (in->op == IR_COLLECTION_RELEASE &&
                    !suru_type_is_reference(in->a_type)) {
                    free(temp_types); free(def_block); free(def_idx);
                    free(reachable); free(pred); free(dom);
                    return fail_v(err_out, "release requires a reference value");
                }
                if (in->op == IR_COLLECTION_DETACH) {
                    if (!suru_type_is_collection(in->a_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "ownership op requires a collection");
                    }
                }

                if (in->op == IR_TEXT_BYTE_LEN) {
                    if (in->a_type != TYPE_TEXT || in->dest_type != TYPE_INT) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "text.byte_len type mismatch");
                    }
                }
                if (in->op == IR_TEXT_CHAR_AT_BYTE ||
                    in->op == IR_TEXT_ADVANCE) {
                    if (in->a_type != TYPE_TEXT || in->b_type != TYPE_INT ||
                        (in->op == IR_TEXT_CHAR_AT_BYTE
                             ? in->dest_type != TYPE_TEXT
                             : in->dest_type != TYPE_INT)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "text cursor op type mismatch");
                    }
                }
                if (in->op == IR_ARGS_COUNT) {
                    if (in->dest_type != TYPE_INT || in->a_temp >= 0) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "args.count type mismatch");
                    }
                }
                if (in->op == IR_ARG) {
                    if (in->a_type != TYPE_INT || in->dest_type != TYPE_TEXT) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "args.arg requires an Int index");
                    }
                }
                if (in->op == IR_FAIL_WITH) {
                    if (in->a_type != TYPE_INT || in->b_type != TYPE_TEXT ||
                        in->dest >= 0) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "fail_with requires Int, Text");
                    }
                }
                if (in->op == IR_FILE_EXISTS) {
                    if (in->a_type != TYPE_TEXT || in->dest_type != TYPE_BOOL) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "file.exists requires a Text path");
                    }
                }
                if (in->op == IR_TEXT_CHAR_CODE) {
                    if (in->a_type != TYPE_TEXT || in->dest_type != TYPE_INT) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "text.char_code requires a Text");
                    }
                }
                if (in->op == IR_GLOBAL_LOAD || in->op == IR_GLOBAL_INIT ||
                    in->op == IR_GLOBAL_STORE) {
                    const IrGlobal *gdecl = NULL;
                    for (int gi = 0; gi < m->n_globals; gi++) {
                        if (in->target && strcmp(m->globals[gi].slot, in->target) == 0) {
                            gdecl = &m->globals[gi];
                            break;
                        }
                    }
                    if (!gdecl) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "global op targets an undeclared slot");
                    }
                    SuruType seen = in->op == IR_GLOBAL_LOAD ? in->dest_type : in->a_type;
                    if (seen != gdecl->type) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "global op type disagrees with declaration");
                    }
                    if (in->op == IR_GLOBAL_STORE && !gdecl->mutable_) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "store to an immutable global");
                    }
                }
                if (in->op == IR_TEXT_JOIN) {
                    if (in->a_type != TYPE_TEXT || in->b_type != TYPE_TEXT ||
                        in->dest_type != TYPE_TEXT) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "text.join requires Text operands");
                    }
                }
                if (in->op == IR_TEXT_OF) {
                    if (in->dest_type != TYPE_TEXT ||
                        !(suru_type_is_scalar(in->a_type) ||
                          suru_type_kind(in->a_type) == SURU_TYPE_TEXT)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "text.of operand/result mismatch");
                    }
                }
                if (in->op == IR_TEXT_AT) {
                    if (in->a_type != TYPE_TEXT || in->b_type != TYPE_INT ||
                        in->dest_type != TYPE_TEXT) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "text.at type mismatch");
                    }
                }
                if (in->op == IR_TEXT_GATHER) {
                    if (!suru_type_is_list(in->a_type) ||
                        suru_type_kind(suru_type_element(in->a_type)) != SURU_TYPE_TEXT ||
                        in->dest_type != TYPE_TEXT) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "text.gather requires List of Text");
                    }
                }
                if (in->op == IR_TEXT_READ) {
                    if (in->a_type != TYPE_TEXT || in->dest_type != TYPE_TEXT) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "text.read requires a Text path");
                    }
                }
                if (in->op == IR_SET_SORTED) {
                    if (!suru_type_is_set(in->a_type) ||
                        !suru_type_is_list(in->dest_type) ||
                        suru_type_element(in->dest_type) != suru_type_element(in->a_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "set.sorted type mismatch");
                    }
                }
                if (in->op == IR_MAP_SORTED_KEYS) {
                    if (!suru_type_is_map(in->a_type) ||
                        !suru_type_is_list(in->dest_type) ||
                        suru_type_element(in->dest_type) != suru_type_key(in->a_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "map.sorted_keys type mismatch");
                    }
                }
                if (in->op == IR_MAP_KEY_AT) {
                    if (!suru_type_is_map(in->a_type) ||
                        in->b_type != TYPE_INT ||
                        in->dest_type != suru_type_key(in->a_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "map.key_at type mismatch");
                    }
                }
                if (in->op == IR_SET_MAKE) {
                    if (!suru_type_is_set(in->dest_type) ||
                        in->a_type != suru_type_element(in->dest_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "set.make element type mismatch");
                    }
                }
                if (in->op == IR_SET_ADD || in->op == IR_SET_DISCARD) {
                    if (!suru_type_is_set(in->a_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "set mutation requires a Set target");
                    }
                }
                if (in->op == IR_SET_CONTAINS) {
                    if (!suru_type_is_set(in->a_type) ||
                        in->b_type != suru_type_element(in->a_type) ||
                        in->dest_type != TYPE_BOOL) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "set.contains type mismatch");
                    }
                }
                if (in->op == IR_SET_AT) {
                    if (!suru_type_is_set(in->a_type) ||
                        in->b_type != TYPE_INT ||
                        in->dest_type != suru_type_element(in->a_type)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "set.at type mismatch");
                    }
                }
                if (in->op == IR_SET_UNION || in->op == IR_SET_INTERSECTION ||
                    in->op == IR_SET_DIFFERENCE) {
                    if (!suru_type_is_set(in->a_type) || in->b_type != in->a_type ||
                        in->dest_type != in->a_type) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "set algebra operand/result mismatch");
                    }
                }

                if (in->op == IR_LIST_LEN) {
                    if (!(suru_type_is_collection(in->a_type) ||
                          suru_type_kind(in->a_type) == SURU_TYPE_TEXT) ||
                        in->dest_type != TYPE_INT) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out,
                                      "collection length requires a List or Map "
                                      "and yields Int");
                    }
                }

                if (in->op == IR_BR && !block_exists(fn, in->target)) {
                    free(temp_types); free(def_block); free(def_idx);
                    free(reachable); free(pred); free(dom);
                    if (err_out) {
                        size_t sz = strlen(in->target ? in->target : "?") + 64;
                        *err_out = (char *)malloc(sz);
                        snprintf(*err_out, sz, "branch to unknown label '%s' in fn '%s'",
                                 in->target ? in->target : "?", fn->name);
                    }
                    return 0;
                }
                if (in->op == IR_BR_COND) {
                    if (!block_exists(fn, in->target) ||
                        !block_exists(fn, in->target2)) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "branch to unknown label");
                    }
                    if (in->a_type != TYPE_BOOL) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "conditional branch requires Bool");
                    }
                }
                if (in->op == IR_CALL) {
                    const IrFunction *callee = find_fn_ir(m, in->target);
                    if (!callee) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "call to unknown function");
                    }
                    if (in->n_args != callee->n_params) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "call arity does not match callee signature");
                    }
                    for (int a = 0; a < in->n_args; a++) {
                        int t = in->arg_temps[a];
                        SuruType actual = (t >= 0 && t < ntemps) ? temp_types[t] : TYPE_NONE;
                        if (actual != TYPE_NONE && actual != callee->params[a].type) {
                            free(temp_types); free(def_block); free(def_idx);
                            free(reachable); free(pred); free(dom);
                            return fail_v(err_out, "call argument type does not match callee parameter");
                        }
                    }
                    if (in->dest >= 0 && in->dest_type != callee->ret_type) {
                        free(temp_types); free(def_block); free(def_idx);
                        free(reachable); free(pred); free(dom);
                        return fail_v(err_out, "call result type does not match callee return type");
                    }
                }
                if (in->op == IR_RET) {
                    if (fn->ret_type == TYPE_NOTHING) {
                        if (in->a_temp >= 0) {
                            free(temp_types); free(def_block); free(def_idx);
                            free(reachable); free(pred); free(dom);
                            return fail_v(err_out, "Nothing function returns a value");
                        }
                    } else {
                        if (in->a_temp < 0) {
                            free(temp_types); free(def_block); free(def_idx);
                            free(reachable); free(pred); free(dom);
                            return fail_v(err_out, "typed function requires a returned value");
                        }
                        if (in->a_type != fn->ret_type) {
                            free(temp_types); free(def_block); free(def_idx);
                            free(reachable); free(pred); free(dom);
                            return fail_v(err_out, "return type does not match function signature");
                        }
                    }
                }
            }
        }

        free(temp_types);
        free(def_block);
        free(def_idx);
        free(reachable);
        free(pred);
        free(dom);
    }
    {
        char *own_cls = NULL;
        char *own_msg = NULL;
        if (!ir_ownership_verify(m, &own_cls, &own_msg)) {
            size_t need = strlen(own_cls ? own_cls : "unknown-ownership") +
                          (own_msg ? strlen(own_msg) : 0) + 32;
            char *buf = (char *)malloc(need);
            if (buf) {
                snprintf(buf, need, "ownership-%s: %s",
                         own_cls ? own_cls : "unknown-ownership",
                         own_msg ? own_msg : "ownership verification failed");
                *err_out = buf;
            } else {
                *err_out = xstrdup("ownership verification failed");
            }
            free(own_cls);
            free(own_msg);
            return 0;
        }
        free(own_cls);
        free(own_msg);
    }
    if (m->bounded_mode) {
        char *bnd_cls = NULL;
        char *bnd_msg = NULL;
        char *bnd_detail = NULL;
        if (!ir_bounded_verify_diag(m, &bnd_cls, &bnd_msg, &bnd_detail)) {
            size_t need = strlen(bnd_cls ? bnd_cls : "bounded-unsupported") +
                          (bnd_msg ? strlen(bnd_msg) : 0) + 32;
            char *buf = (char *)malloc(need);
            if (buf) {
                snprintf(buf, need, "%s: %s",
                         bnd_cls ? bnd_cls : "bounded-unsupported",
                         bnd_msg ? bnd_msg : "bounded verification failed");
                *err_out = buf;
            } else {
                *err_out = xstrdup("bounded verification failed");
            }
            free(bnd_cls);
            free(bnd_msg);
            g_last_verify_detail = bnd_detail;
            return 0;
        }
        free(bnd_cls);
        free(bnd_msg);
        free(bnd_detail);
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
                    case IR_UNREACHABLE:
                        printf("unreachable");
                        break;
                    case IR_LIST_MAKE:
                        printf("%%t%d = list.make %s(", in->dest,
                               suru_type_to_string(in->dest_type));
                        for (int a = 0; a < in->n_args; a++) {
                            if (a) printf(", ");
                            printf("%%t%d", in->arg_temps[a]);
                        }
                        printf(")");
                        break;
                    case IR_LIST_AT:
                        printf("%%t%d = list.at %%t%d, %%t%d",
                               in->dest, in->a_temp, in->b_temp);
                        break;
                    case IR_LIST_LEN:
                        printf("%%t%d = collection.len %%t%d", in->dest, in->a_temp);
                        break;
                    case IR_SET_MAKE:
                        printf("%%t%d = set.make %s(", in->dest,
                               suru_type_to_string(in->dest_type));
                        for (int a = 0; a < in->n_args; a++) {
                            if (a) printf(", ");
                            printf("%%t%d", in->arg_temps[a]);
                        }
                        printf(")");
                        break;
                    case IR_SET_ADD:
                        printf("set.add %s, %%t%d",
                               in->target ? in->target : "?", in->a_temp);
                        break;
                    case IR_SET_DISCARD:
                        printf("set.discard %s, %%t%d",
                               in->target ? in->target : "?", in->a_temp);
                        break;
                    case IR_SET_CONTAINS:
                        printf("%%t%d = set.contains %%t%d, %%t%d",
                               in->dest, in->a_temp, in->b_temp);
                        break;
                    case IR_TEXT_JOIN:
                        printf("%%t%d = text.join %%t%d, %%t%d",
                               in->dest, in->a_temp, in->b_temp);
                        break;
                    case IR_TEXT_OF:
                        printf("%%t%d = text.of %%t%d (%s)",
                               in->dest, in->a_temp,
                               suru_type_to_string(in->a_type));
                        break;
                    case IR_TEXT_AT:
                        printf("%%t%d = text.at %%t%d, %%t%d",
                               in->dest, in->a_temp, in->b_temp);
                        break;
                    case IR_TEXT_GATHER:
                        printf("%%t%d = text.gather %%t%d",
                               in->dest, in->a_temp);
                        break;
                    case IR_TEXT_READ:
                        printf("%%t%d = text.read %%t%d",
                               in->dest, in->a_temp);
                        break;
                    case IR_SET_SORTED:
                        printf("%%t%d = set.sorted %%t%d",
                               in->dest, in->a_temp);
                        break;
                    case IR_MAP_SORTED_KEYS:
                        printf("%%t%d = map.sorted_keys %%t%d",
                               in->dest, in->a_temp);
                        break;
                    case IR_MAP_KEY_AT:
                        printf("%%t%d = map.key_at %%t%d, %%t%d",
                               in->dest, in->a_temp, in->b_temp);
                        break;
                    case IR_SET_AT:
                        printf("%%t%d = set.at %%t%d, %%t%d",
                               in->dest, in->a_temp, in->b_temp);
                        break;
                    case IR_SET_UNION:
                    case IR_SET_INTERSECTION:
                    case IR_SET_DIFFERENCE:
                        printf("%%t%d = set.%s %%t%d, %%t%d", in->dest,
                               in->op == IR_SET_UNION ? "union" :
                               in->op == IR_SET_INTERSECTION ? "intersection" :
                                                               "difference",
                               in->a_temp, in->b_temp);
                        break;
                    case IR_MAP_MAKE:
                        printf("%%t%d = map.make %s(", in->dest,
                               suru_type_to_string(in->dest_type));
                        for (int a = 0; a + 1 < in->n_args; a += 2) {
                            if (a) printf(", ");
                            printf("%%t%d to %%t%d", in->arg_temps[a],
                                   in->arg_temps[a + 1]);
                        }
                        printf(")");
                        break;
                    case IR_MAP_GET:
                        printf("%%t%d = map.get %%t%d, %%t%d",
                               in->dest, in->a_temp, in->b_temp);
                        break;
                    case IR_MAP_CONTAINS:
                        printf("%%t%d = map.contains %%t%d, %%t%d",
                               in->dest, in->a_temp, in->b_temp);
                        break;
                    case IR_LIST_APPEND:
                        printf("list.append %s, %%t%d",
                               in->target ? in->target : "?", in->a_temp);
                        break;
                    case IR_LIST_REPLACE:
                        printf("list.replace %s, %%t%d, %%t%d",
                               in->target ? in->target : "?", in->a_temp,
                               in->b_temp);
                        break;
                    case IR_LIST_REMOVE:
                        printf("list.remove %s, %%t%d",
                               in->target ? in->target : "?", in->a_temp);
                        break;
                    case IR_MAP_INSERT:
                        printf("map.insert %s, %%t%d, %%t%d",
                               in->target ? in->target : "?", in->a_temp,
                               in->b_temp);
                        break;
                    case IR_MAP_REPLACE:
                        printf("map.replace %s, %%t%d, %%t%d",
                               in->target ? in->target : "?", in->a_temp,
                               in->b_temp);
                        break;
                    case IR_MAP_REMOVE:
                        printf("map.remove %s, %%t%d",
                               in->target ? in->target : "?", in->a_temp);
                        break;
                    case IR_COLLECTION_DETACH:
                        printf("collection.detach %s (%s)",
                               in->target ? in->target : "?",
                               suru_type_to_string(in->a_type));
                        break;
                    case IR_COLLECTION_RELEASE:
                        printf("collection.release %s (%s)",
                               in->target ? in->target : "?",
                               suru_type_to_string(in->a_type));
                        break;
                    case IR_TEXT_BYTE_LEN:
                        printf("%%t%d = text.byte_len %%t%d", in->dest, in->a_temp);
                        break;
                    case IR_TEXT_CHAR_AT_BYTE:
                        printf("%%t%d = text.char_at_byte %%t%d, %%t%d",
                               in->dest, in->a_temp, in->b_temp);
                        break;
                    case IR_TEXT_ADVANCE:
                        printf("%%t%d = text.advance %%t%d, %%t%d",
                               in->dest, in->a_temp, in->b_temp);
                        break;
                    case IR_ARGS_COUNT:
                        printf("%%t%d = args.count", in->dest);
                        break;
                    case IR_ARG:
                        printf("%%t%d = args.arg %%t%d", in->dest, in->a_temp);
                        break;
                    case IR_FAIL_WITH:
                        printf("fail_with %%t%d, %%t%d",
                               in->a_temp, in->b_temp);
                        break;
                    case IR_FILE_EXISTS:
                        printf("%%t%d = file.exists %%t%d",
                               in->dest, in->a_temp);
                        break;
                    case IR_TEXT_CHAR_CODE:
                        printf("%%t%d = text.char_code %%t%d",
                               in->dest, in->a_temp);
                        break;
                    case IR_GLOBAL_LOAD:
                        printf("%%t%d = global.load %s (%s)", in->dest,
                               in->target ? in->target : "?",
                               suru_type_to_string(in->dest_type));
                        break;
                    case IR_GLOBAL_INIT:
                        printf("global.init %s, %%t%d", in->target ? in->target : "?",
                               in->a_temp);
                        break;
                    case IR_GLOBAL_STORE:
                        printf("global.store %s, %%t%d",
                               in->target ? in->target : "?", in->a_temp);
                        break;
                }
                printf("\n");
            }
        }
        printf("\n");
    }
}
