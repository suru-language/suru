/*
 * LLVM backend (Milestones 6 / 0.2). ALL LLVM usage lives in this file.
 *
 * Translates verified SURU IR to an LLVM module and emits a native object.
 *
 * Type mapping: Int -> i64, Text -> i8*, Bool -> i1, Nothing -> void.
 * The IR function named "_suru_entry" (top-level statements) becomes LLVM
 * `main` (i32, returns 0). Other IR functions map by name.
 * Variables become allocas in the entry block; function parameters are
 * allocas initialized from the incoming argument values.
 */
#include "suru/backend.h"
#include <llvm-c/Core.h>
#include <llvm-c/Analysis.h>
#include <llvm-c/Target.h>
#include <llvm-c/TargetMachine.h>
#include <alloca.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* IR entry function name (corresponds to top-level statements). */
#define SURU_IR_ENTRY "_suru_entry"

/* ------------------------------------------------------------------ */
/*  Small growable maps (name -> value)                                 */
/* ------------------------------------------------------------------ */
typedef struct { char *name; LLVMValueRef val; } NamedVal;
typedef struct { NamedVal *items; int n; int cap; } ValMap;

static void vmap_put(ValMap *m, const char *name, LLVMValueRef val) {
    for (int i = 0; i < m->n; i++) {
        if (strcmp(m->items[i].name, name) == 0) {
            m->items[i].val = val;
            return;
        }
    }
    if (m->n >= m->cap) {
        m->cap = m->cap ? m->cap * 2 : 16;
        m->items = (NamedVal *)realloc(m->items, (size_t)m->cap * sizeof(NamedVal));
    }
    size_t len = strlen(name) + 1;
    char *copy = (char *)malloc(len);
    memcpy(copy, name, len);
    m->items[m->n].name = copy;
    m->items[m->n].val = val;
    m->n++;
}

static LLVMValueRef vmap_get(ValMap *m, const char *name) {
    for (int i = 0; i < m->n; i++) {
        if (strcmp(m->items[i].name, name) == 0) return m->items[i].val;
    }
    return NULL;
}

static void vmap_free(ValMap *m) {
    for (int i = 0; i < m->n; i++) free(m->items[i].name);
    free(m->items);
    m->items = NULL;
    m->n = m->cap = 0;
}

/* ------------------------------------------------------------------ */
/*  Backend context                                                     */
/* ------------------------------------------------------------------ */
typedef struct {
    LLVMContextRef ctx;
    LLVMModuleRef module;
    LLVMBuilderRef builder;
    char *err_buf;
    size_t err_cap;

    LLVMTypeRef ty_i64;
    LLVMTypeRef ty_i32;
    LLVMTypeRef ty_i1;
    LLVMTypeRef ty_void;
    LLVMTypeRef ty_ptr;

    LLVMValueRef fn_show_int;
    LLVMValueRef fn_show_text;
    LLVMValueRef fn_show_bool;
    LLVMValueRef fn_strcmp;
    LLVMTypeRef ty_show_int_fn;
    LLVMTypeRef ty_show_text_fn;
    LLVMTypeRef ty_show_bool_fn;
    LLVMTypeRef ty_strcmp_fn;

    /* list runtime */
    LLVMValueRef fn_show_list;
    LLVMValueRef fn_list_int;
    LLVMValueRef fn_list_text;
    LLVMValueRef fn_list_bool;
    LLVMValueRef fn_list_length;
    LLVMValueRef fn_list_at_int;
    LLVMValueRef fn_list_at_text;
    LLVMValueRef fn_list_at_bool;
    LLVMValueRef fn_list_at_ref;
    LLVMTypeRef ty_show_list_fn;
    LLVMTypeRef ty_list_int_fn;
    LLVMTypeRef ty_list_text_fn;
    LLVMTypeRef ty_list_bool_fn;
    LLVMTypeRef ty_list_length_fn;
    LLVMTypeRef ty_list_at_int_fn;
    LLVMTypeRef ty_list_at_text_fn;
    LLVMTypeRef ty_list_at_bool_fn;
    LLVMTypeRef ty_list_at_ref_fn;

    const char *source_file;
    const IrModule *ir_module;

    /* global slots: storage + initialization flag, created lazily and
     * shared by every function in the module. */
    struct BackendGlobal {
        const char *slot;
        const char *name;
        LLVMValueRef storage;
        LLVMValueRef initialized;
        int mutable_;
    } *globals;
    int n_globals;

    /* name -> declared LLVM function type (for LLVMBuildCall2). */
    struct { char *name; LLVMTypeRef ty; } *fn_types;
    int n_fn_types;
    int bounded;
    LLVMTypeRef ty_btext;
    struct { char *imm; LLVMValueRef desc; } *btext_lits;
    int n_btext_lits;
} Backend;

static void fn_type_put(Backend *b, const char *name, LLVMTypeRef ty) {
    b->fn_types = realloc(b->fn_types,
        (size_t)(b->n_fn_types + 1) * sizeof(*b->fn_types));
    size_t len = strlen(name) + 1;
    char *copy = (char *)malloc(len);
    memcpy(copy, name, len);
    b->fn_types[b->n_fn_types].name = copy;
    b->fn_types[b->n_fn_types].ty = ty;
    b->n_fn_types++;
}

static LLVMTypeRef fn_type_get(Backend *b, const char *name) {
    for (int i = 0; i < b->n_fn_types; i++) {
        if (strcmp(b->fn_types[i].name, name) == 0) return b->fn_types[i].ty;
    }
    return NULL;
}

static int fail(Backend *b, const char *msg) {
    if (b->err_buf && b->err_cap > 0) {
        snprintf(b->err_buf, b->err_cap, "%s", msg);
    }
    return 1;
}

static LLVMTypeRef llvm_type_of(Backend *b, SuruType t) {
    if (suru_type_is_reference(t)) return b->ty_ptr;
    switch (suru_type_kind(t)) {
        case SURU_TYPE_INT:  return b->ty_i64;
        case SURU_TYPE_TEXT: return b->ty_ptr; /* unreachable: reference */
        case SURU_TYPE_BOOL: return b->ty_i1;
        case SURU_TYPE_NOTHING: return b->ty_void;
        default: return b->ty_i64;
    }
}

static int bnd_ret_is_text(const IrFunction *fn) {
    if (!fn) return 0;
    return fn->ret_type == TYPE_TEXT ||
           suru_type_kind(fn->ret_type) == SURU_TYPE_TEXT;
}

/* ------------------------------------------------------------------ */
/*  Function generation                                                 */
/* ------------------------------------------------------------------ */
typedef struct {
    Backend *be;
    IrFunction *fn;
    LLVMBasicBlockRef *blocks; /* parallel to fn->blocks */
    LLVMValueRef *temps;        /* temp_id -> value */
    int temps_cap;
    ValMap vars;                /* slot name -> alloca */
    int is_main_entry;
    int list_counter;           /* unique names for list value arrays */
    LLVMValueRef btext_out;     /* bounded Text-return caller out descriptor */
} FnGen;

static void temp_set(FnGen *g, int id, LLVMValueRef v) {
    if (id < 0) return;
    if (id >= g->temps_cap) {
        int old = g->temps_cap;
        g->temps_cap = id + 16;
        g->temps = (LLVMValueRef *)realloc(g->temps,
                                            (size_t)g->temps_cap * sizeof(LLVMValueRef));
        for (int i = old; i < g->temps_cap; i++) g->temps[i] = NULL;
    }
    g->temps[id] = v;
}

static LLVMValueRef temp_get(FnGen *g, int id) {
    if (id < 0 || id >= g->temps_cap) return NULL;
    return g->temps[id];
}

static long long btext_cp_count(const char *s) {
    long long count = 0;
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++)
        if ((*p & 0xC0) != 0x80) count++;
    return count;
}

static LLVMValueRef backend_btext_literal(Backend *be, const char *imm) {
    const char *s = imm ? imm : "";
    for (int i = 0; i < be->n_btext_lits; i++)
        if (strcmp(be->btext_lits[i].imm, s) == 0)
            return be->btext_lits[i].desc;
    unsigned len = (unsigned)strlen(s);
    LLVMValueRef bytes = LLVMConstStringInContext(be->ctx, s, len, 0);
    char bname[64], dname[64];
    int id = be->n_btext_lits;
    snprintf(bname, sizeof(bname), "btext_bytes.%d", id);
    snprintf(dname, sizeof(dname), "btext.%d", id);
    LLVMValueRef bg = LLVMAddGlobal(be->module, LLVMTypeOf(bytes), bname);
    LLVMSetInitializer(bg, bytes);
    LLVMSetGlobalConstant(bg, 1);
    LLVMSetLinkage(bg, LLVMInternalLinkage);
    LLVMValueRef fields[5] = {
        bg,
        LLVMConstInt(be->ty_i64, (unsigned long long)len, 0),
        LLVMConstInt(be->ty_i64, (unsigned long long)btext_cp_count(s), 0),
        LLVMConstInt(be->ty_i64, 0, 0),
        LLVMConstInt(be->ty_i64, 1, 0)
    };
    LLVMValueRef init = LLVMConstNamedStruct(be->ty_btext, fields, 5);
    LLVMValueRef dg = LLVMAddGlobal(be->module, be->ty_btext, dname);
    LLVMSetInitializer(dg, init);
    LLVMSetGlobalConstant(dg, 1);
    LLVMSetLinkage(dg, LLVMInternalLinkage);
    be->btext_lits = realloc(be->btext_lits,
        (size_t)(be->n_btext_lits + 1) * sizeof(*be->btext_lits));
    char *imm_copy = (char *)malloc(strlen(s) + 1);
    if (imm_copy) strcpy(imm_copy, s);
    be->btext_lits[be->n_btext_lits].imm = imm_copy;
    be->btext_lits[be->n_btext_lits].desc = dg;
    be->n_btext_lits++;
    return dg;
}

static void backend_free_btext_lits(Backend *be) {
    for (int i = 0; i < be->n_btext_lits; i++)
        free(be->btext_lits[i].imm);
    free(be->btext_lits);
    be->btext_lits = NULL;
    be->n_btext_lits = 0;
}

static long long text_slot_bound(FnGen *g, const char *slot, int depth);
static long long text_temp_bound(FnGen *g, int temp, int depth) {
    if (temp < 0 || depth > 32) return -1;
    const IrInstr *def = NULL;
    for (int bi = 0; bi < g->fn->n_blocks && !def; bi++) {
        const IrBlock *blk = &g->fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++) {
            if (blk->instrs[k].dest == temp && blk->instrs[k].dest >= 0) {
                def = &blk->instrs[k];
                break;
            }
        }
    }
    if (!def) return -1;
    switch (def->op) {
        case IR_CONST_TEXT:
            return (long long)strlen(def->a_text ? def->a_text : "");
        case IR_TEXT_AT:
        case IR_TEXT_CHAR_AT_BYTE:
            return 4;
        case IR_TEXT_JOIN: {
            long long a = text_temp_bound(g, def->a_temp, depth + 1);
            long long b = text_temp_bound(g, def->b_temp, depth + 1);
            if (a < 0 || b < 0 || a > 1048576 - b) return -1;
            return a + b;
        }
        case IR_TEXT_OF:
            if (suru_type_kind(def->a_type) == SURU_TYPE_TEXT)
                return text_temp_bound(g, def->a_temp, depth + 1);
            if (def->a_type == TYPE_BOOL) return 5;
            if (def->a_type == TYPE_INT) return 20;
            return -1;
        case IR_LOAD:
            return text_slot_bound(g, def->target, depth + 1);
        case IR_GLOBAL_LOAD: {
            const IrModule *m = g->be->ir_module;
            if (!m) return -1;
            for (int fi = 0; fi < m->n_functions; fi++) {
                const IrFunction *fn = &m->functions[fi];
                for (int bi = 0; bi < fn->n_blocks; bi++) {
                    const IrBlock *blk = &fn->blocks[bi];
                    for (int k = 0; k < blk->n_instrs; k++) {
                        const IrInstr *in = &blk->instrs[k];
                        if (in->op == IR_GLOBAL_INIT && in->target &&
                            def->target && strcmp(in->target, def->target) == 0) {
                            for (int bi2 = 0; bi2 < fn->n_blocks; bi2++) {
                                const IrBlock *b2 = &fn->blocks[bi2];
                                for (int k2 = 0; k2 < b2->n_instrs; k2++) {
                                    const IrInstr *d2 = &b2->instrs[k2];
                                    if (d2->op == IR_CONST_TEXT &&
                                        d2->dest == in->a_temp)
                                        return (long long)strlen(d2->a_text ? d2->a_text : "");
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

static long long text_slot_bound(FnGen *g, const char *slot, int depth) {
    if (!slot || depth > 32) return -1;
    long long best = -1;
    const IrFunction *fn = g->fn;
    for (int bi = 0; bi < fn->n_blocks; bi++) {
        const IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++) {
            const IrInstr *in = &blk->instrs[k];
            if ((in->op == IR_STORE || in->op == IR_GLOBAL_INIT) &&
                in->target && strcmp(in->target, slot) == 0 &&
                suru_type_is_reference(in->a_type)) {
                long long b = text_temp_bound(g, in->a_temp, depth + 1);
                if (b < 0) return -1;
                if (b > best) best = b;
            }
        }
    }
    return best;
}

static long long coll_slot_cap(FnGen *g, const char *slot, int depth);
static long long coll_temp_cap(FnGen *g, int temp, int depth) {
    if (temp < 0 || depth > 32) return -1;
    const IrInstr *def = NULL;
    for (int bi = 0; bi < g->fn->n_blocks && !def; bi++) {
        const IrBlock *blk = &g->fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++) {
            if (blk->instrs[k].dest == temp && blk->instrs[k].dest >= 0) {
                def = &blk->instrs[k];
                break;
            }
        }
    }
    if (!def) return -1;
    switch (def->op) {
        case IR_MAP_MAKE: {
            int entries = def->n_args / 2;
            return entries > 8 ? entries : 8;
        }
        case IR_SET_MAKE:
            return def->n_args > 8 ? def->n_args : 8;
        case IR_SET_UNION: {
            long long a = coll_temp_cap(g, def->a_temp, depth + 1);
            long long b = coll_temp_cap(g, def->b_temp, depth + 1);
            if (a < 0 || b < 0 || a > 1048576 - b) return -1;
            return a + b;
        }
        case IR_SET_INTERSECTION: {
            long long a = coll_temp_cap(g, def->a_temp, depth + 1);
            long long b = coll_temp_cap(g, def->b_temp, depth + 1);
            if (a < 0 || b < 0) return -1;
            return a < b ? a : b;
        }
        case IR_SET_DIFFERENCE:
        case IR_SET_SORTED:
        case IR_MAP_SORTED_KEYS:
            return coll_temp_cap(g, def->a_temp, depth + 1);
        case IR_LOAD:
            return coll_slot_cap(g, def->target, depth + 1);
        default:
            return -1;
    }
}

static long long coll_slot_cap(FnGen *g, const char *slot, int depth) {
    if (!slot || depth > 32) return -1;
    long long best = -1;
    const IrFunction *fn = g->fn;
    for (int bi = 0; bi < fn->n_blocks; bi++) {
        const IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++) {
            const IrInstr *in = &blk->instrs[k];
            if (in->op != IR_STORE || !in->target ||
                strcmp(in->target, slot) != 0)
                continue;
            int is_ms = (suru_type_is_map(in->a_type) &&
                         suru_type_key(in->a_type) == TYPE_INT &&
                         (suru_type_value(in->a_type) == TYPE_INT ||
                          suru_type_value(in->a_type) == TYPE_BOOL)) ||
                        (suru_type_is_set(in->a_type) &&
                         (suru_type_element(in->a_type) == TYPE_INT ||
                          suru_type_element(in->a_type) == TYPE_BOOL));
            if (!is_ms) continue;
            long long c = coll_temp_cap(g, in->a_temp, depth + 1);
            if (c < 0) return -1;
            if (best < 0) best = c;
            else if (best != c) return -1;
        }
    }
    return best;
}

static LLVMValueRef entry_array_alloca(FnGen *g, LLVMTypeRef elem,
                                       unsigned count, const char *name);
static LLVMValueRef text_desc_alloca(FnGen *g, const char *name) {
    return entry_array_alloca(g, g->be->ty_btext, 1, name);
}

static LLVMValueRef text_buf_alloca(FnGen *g, long long cap, const char *name) {
    unsigned n = (unsigned)(cap > 0 ? cap : 1);
    if (n > 1048576u) n = 1048576u;
    return entry_array_alloca(g, LLVMInt8TypeInContext(g->be->ctx), n, name);
}

static LLVMValueRef rt_call(Backend *be, const char *name,
                            LLVMValueRef *args, unsigned n, const char *nm);

/* Operand A may be an inline immediate placed by the optimizer's constant
 * propagation (a_temp == -1 with a_int/a_bool/a_text set). Materialize such
 * an operand; *owned is set when the caller must release it (reference
 * values only). Returns NULL when the operand is not representable. */
static LLVMValueRef a_operand(FnGen *g, const IrInstr *in, int *owned) {
    Backend *be = g->be;
    *owned = 0;
    if (in->a_temp >= 0) return temp_get(g, in->a_temp);
    switch (suru_type_kind(in->a_type)) {
        case SURU_TYPE_INT:
            return LLVMConstInt(be->ty_i64, (unsigned long long)in->a_int, 0);
        case SURU_TYPE_BOOL:
            return LLVMConstInt(be->ty_i1, in->a_bool ? 1 : 0, 0);
        case SURU_TYPE_TEXT: {
            if (be->bounded)
                return backend_btext_literal(be, in->a_text ? in->a_text : "");
            LLVMValueRef cstr = LLVMBuildGlobalStringPtr(
                be->builder, in->a_text ? in->a_text : "", "immtext");
            LLVMValueRef arg[1] = { cstr };
            LLVMValueRef v = rt_call(be, "suru_text_from_cstr", arg, 1, "immv");
            if (v) *owned = 1;
            return v;
        }
        default:
            return NULL;
    }
}

/* Resolve (creating on first use) the native storage for an IR global slot.
 * Returns NULL when the name is not a module global, in which case callers
 * fall back to a function-local alloca. */
static LLVMValueRef backend_global_storage(Backend *be, const char *name,
                                           LLVMValueRef *out_flag,
                                           int *out_mutable,
                                           const char **out_name) {
    if (!be->ir_module) return NULL;
    const IrGlobal *decl = NULL;
    for (int i = 0; i < be->ir_module->n_globals; i++) {
        if (strcmp(be->ir_module->globals[i].slot, name) == 0) {
            decl = &be->ir_module->globals[i];
            break;
        }
    }
    if (!decl) return NULL;
    for (int i = 0; i < be->n_globals; i++) {
        if (strcmp(be->globals[i].slot, decl->slot) == 0) {
            if (out_flag) *out_flag = be->globals[i].initialized;
            if (out_mutable) *out_mutable = be->globals[i].mutable_;
            if (out_name) *out_name = be->globals[i].name;
            return be->globals[i].storage;
        }
    }
    be->globals = realloc(be->globals,
        (size_t)(be->n_globals + 1) * sizeof(*be->globals));
    struct BackendGlobal *bg = &be->globals[be->n_globals++];
    bg->slot = decl->slot;
    bg->name = decl->name;
    bg->mutable_ = decl->mutable_;

    LLVMTypeRef ty = llvm_type_of(be, decl->type);
    char storage_name[256], flag_name[256];
    snprintf(storage_name, sizeof(storage_name), "g_%s", decl->name);
    snprintf(flag_name, sizeof(flag_name), "g_init_%s", decl->name);
    bg->storage = LLVMAddGlobal(be->module, ty, storage_name);
    LLVMSetInitializer(bg->storage, LLVMConstNull(ty));
    LLVMSetLinkage(bg->storage, LLVMInternalLinkage);
    bg->initialized = LLVMAddGlobal(be->module, be->ty_i1, flag_name);
    LLVMSetInitializer(bg->initialized, LLVMConstNull(be->ty_i1));
    LLVMSetLinkage(bg->initialized, LLVMInternalLinkage);

    if (out_flag) *out_flag = bg->initialized;
    if (out_mutable) *out_mutable = bg->mutable_;
    if (out_name) *out_name = bg->name;
    return bg->storage;
}

static LLVMValueRef var_alloca(FnGen *g, LLVMTypeRef ty, const char *name) {
    LLVMValueRef existing = vmap_get(&g->vars, name);
    if (existing) return existing;
    Backend *be = g->be;
    LLVMValueRef global = backend_global_storage(be, name, NULL, NULL, NULL);
    if (global) {
        vmap_put(&g->vars, name, global);
        return global;
    }
    LLVMBuilderRef entry_b = LLVMCreateBuilderInContext(be->ctx);
    LLVMBasicBlockRef entry = g->blocks[0];
    LLVMValueRef first = LLVMGetFirstInstruction(entry);
    if (first) {
        LLVMPositionBuilder(entry_b, entry, first);
    } else {
        LLVMPositionBuilderAtEnd(entry_b, entry);
    }
    LLVMValueRef slot = LLVMBuildAlloca(entry_b, ty, name);
    if (ty == be->ty_ptr) {
        /* Collection/text slots start null so the first store's
         * release-previous step is always safe. */
        LLVMBuildStore(entry_b, LLVMConstPointerNull(ty), slot);
    }
    LLVMDisposeBuilder(entry_b);
    vmap_put(&g->vars, name, slot);
    return slot;
}

/* Allocate an array of `count` elements at the start of the entry block,
 * so repeated execution (e.g. in loops) reuses one stack slot. */
static LLVMValueRef entry_array_alloca(FnGen *g, LLVMTypeRef elem,
                                       unsigned count, const char *name) {
    Backend *be = g->be;
    LLVMBuilderRef entry_b = LLVMCreateBuilderInContext(be->ctx);
    LLVMBasicBlockRef entry = g->blocks[0];
    LLVMValueRef first = LLVMGetFirstInstruction(entry);
    if (first) LLVMPositionBuilder(entry_b, entry, first);
    else LLVMPositionBuilderAtEnd(entry_b, entry);
    LLVMValueRef arr = LLVMBuildArrayAlloca(
        entry_b, elem, LLVMConstInt(be->ty_i64, count, 0), name);
    LLVMDisposeBuilder(entry_b);
    return arr;
}

/* Call a declared runtime function by name. */
static LLVMValueRef rt_call(Backend *be, const char *name,
                            LLVMValueRef *args, unsigned n, const char *nm) {
    LLVMValueRef callee = LLVMGetNamedFunction(be->module, name);
    LLVMTypeRef ty = fn_type_get(be, name);
    if (!callee || !ty) return NULL;
    return LLVMBuildCall2(be->builder, ty, callee, args, n, nm);
}

static void rt_retain(Backend *be, LLVMValueRef v) {
    if (!v) return;
    LLVMValueRef args[1] = { v };
    (void)rt_call(be, "suru_retain", args, 1, "");
}

static void rt_release(Backend *be, LLVMValueRef v) {
    if (!v) return;
    LLVMValueRef args[1] = { v };
    (void)rt_call(be, "suru_release", args, 1, "");
}

/* Bool i1 -> i64 for runtime scalar slots. */
static LLVMValueRef as_rt_scalar(Backend *be, LLVMValueRef v, SuruType ty) {
    if (ty == TYPE_BOOL) {
        return LLVMBuildZExt(be->builder, v, be->ty_i64, "b2i");
    }
    return v;
}

/* Runtime value-kind constant (matches SuruValueKind in the runtime). */
static LLVMValueRef rt_kind_const(Backend *be, SuruType ty) {
    int k = 1;
    switch (suru_type_kind(ty)) {
        case SURU_TYPE_INT:  k = 1; break;
        case SURU_TYPE_TEXT: k = 2; break;
        case SURU_TYPE_BOOL: k = 3; break;
        case SURU_TYPE_LIST: k = 4; break;
        case SURU_TYPE_MAP:  k = 5; break;
        case SURU_TYPE_SET:  k = 6; break;
        default: k = 1; break;
    }
    return LLVMConstInt(be->ty_i32, (unsigned long long)k, 0);
}


/* One-off stack slot in the entry block (loop-safe), unique per call. */
static LLVMValueRef scratch_alloca(FnGen *g, LLVMTypeRef ty, const char *pfx) {
    char nm[64];
    snprintf(nm, sizeof(nm), "%s.%d", pfx, g->list_counter++);
    return var_alloca(g, ty, nm);
}

/* Split a logical key into the runtime's (key_i, key_s) pair. */
static void key_pair(Backend *be, LLVMValueRef key, SuruType kt,
                     LLVMValueRef *key_i, LLVMValueRef *key_s) {
    if (suru_type_is_reference(kt)) {
        *key_i = LLVMConstInt(be->ty_i64, 0, 0);
        *key_s = key;
    } else {
        *key_i = as_rt_scalar(be, key, kt);
        *key_s = LLVMConstPointerNull(be->ty_ptr);
    }
}

/* Split a logical value into the runtime's (val_i, val_s) pair. */
static void value_pair(Backend *be, LLVMValueRef val, SuruType vt,
                       LLVMValueRef *val_i, LLVMValueRef *val_s) {
    if (suru_type_is_reference(vt)) {
        *val_i = LLVMConstInt(be->ty_i64, 0, 0);
        *val_s = val;
    } else {
        *val_i = as_rt_scalar(be, val, vt);
        *val_s = LLVMConstPointerNull(be->ty_ptr);
    }
}

static LLVMValueRef src_file_ptr(FnGen *g) {
    Backend *be = g->be;
    return LLVMBuildGlobalStringPtr(
        be->builder, be->source_file ? be->source_file : "", "srcfile");
}

static LLVMValueRef line_const(FnGen *g, int line) {
    return LLVMConstInt(g->be->ty_i64, (unsigned long long)line, 0);
}

/* Trap with a defined diagnostic if a global's initializer has not run. */
static void emit_global_guard(FnGen *g, LLVMValueRef flag,
                              const char *name, int line) {
    Backend *be = g->be;
    LLVMValueRef ready = LLVMBuildLoad2(be->builder, be->ty_i1, flag, "gready");
    LLVMValueRef not_ready = LLVMBuildNot(be->builder, ready, "gnot");
    LLVMValueRef fn = LLVMGetNamedFunction(be->module, "suru_global_uninitialized");
    LLVMTypeRef ty = fn_type_get(be, "suru_global_uninitialized");
    if (!fn || !ty) return;
    LLVMBasicBlockRef fail_bb = LLVMAppendBasicBlockInContext(
        be->ctx, LLVMGetBasicBlockParent(LLVMGetInsertBlock(be->builder)), "gufail");
    LLVMBasicBlockRef ok_bb = LLVMAppendBasicBlockInContext(
        be->ctx, LLVMGetBasicBlockParent(LLVMGetInsertBlock(be->builder)), "guok");
    LLVMBuildCondBr(be->builder, not_ready, fail_bb, ok_bb);

    LLVMPositionBuilderAtEnd(be->builder, fail_bb);
    LLVMValueRef name_ptr = LLVMBuildGlobalStringPtr(be->builder,
        name ? name : "?", "gname");
    LLVMValueRef args[3] = { name_ptr, src_file_ptr(g), line_const(g, line) };
    LLVMBuildCall2(be->builder, ty, fn, args, 3, "");
    LLVMBuildUnreachable(be->builder);

    LLVMPositionBuilderAtEnd(be->builder, ok_bb);
}

static int gen_instr(FnGen *g, const IrInstr *in);

static int gen_binop(FnGen *g, const IrInstr *in) {
    Backend *be = g->be;
    int a_owned = 0, b_owned = 0;
    LLVMValueRef lhs = a_operand(g, in, &a_owned);
    LLVMValueRef rhs = temp_get(g, in->b_temp);
    if (!lhs || !rhs) {
        if (a_owned) rt_release(be, lhs);
        return 1;
    }
    (void)b_owned;

    LLVMValueRef result = NULL;
    switch (in->binop) {
        case OP_PLUS:  result = LLVMBuildAdd(be->builder, lhs, rhs, "add"); break;
        case OP_MINUS: result = LLVMBuildSub(be->builder, lhs, rhs, "sub"); break;
        case OP_TIMES: result = LLVMBuildMul(be->builder, lhs, rhs, "mul"); break;
        case OP_DIVIDED_BY:
            result = LLVMBuildSDiv(be->builder, lhs, rhs, "div");
            break;
        case OP_REMAINDER_OF:
            result = LLVMBuildSRem(be->builder, lhs, rhs, "rem");
            break;
        case OP_ABOVE:
            result = LLVMBuildICmp(be->builder, LLVMIntSGT, lhs, rhs, "cmp");
            break;
        case OP_BELOW:
            result = LLVMBuildICmp(be->builder, LLVMIntSLT, lhs, rhs, "cmp");
            break;
        case OP_AT_LEAST:
            result = LLVMBuildICmp(be->builder, LLVMIntSGE, lhs, rhs, "cmp");
            break;
        case OP_AT_MOST:
            result = LLVMBuildICmp(be->builder, LLVMIntSLE, lhs, rhs, "cmp");
            break;
        case OP_AND:
            result = LLVMBuildAnd(be->builder, lhs, rhs, "and");
            break;
        case OP_OR:
            result = LLVMBuildOr(be->builder, lhs, rhs, "or");
            break;
        case OP_IS:
        case OP_DIFFERS_FROM: {
            if (be->bounded && suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                LLVMValueRef eqargs[2] = { lhs, rhs };
                LLVMValueRef eq = rt_call(be, "suru_bounded_text_equal",
                                          eqargs, 2, "eqtext");
                if (!eq) return 1;
                LLVMValueRef zero = LLVMConstInt(be->ty_i64, 0, 0);
                LLVMIntPredicate rp = (in->binop == OP_IS) ? LLVMIntNE : LLVMIntEQ;
                result = LLVMBuildICmp(be->builder, rp, eq, zero, "refeq");
                break;
            }
            if (be->bounded && suru_type_is_list(in->a_type) &&
                suru_type_element(in->a_type) == TYPE_TEXT) {
                LLVMValueRef eqargs[2] = { lhs, rhs };
                LLVMValueRef eq = rt_call(be, "suru_bounded_list_text_equal",
                                          eqargs, 2, "eqtl");
                if (!eq) return 1;
                LLVMValueRef zero = LLVMConstInt(be->ty_i64, 0, 0);
                LLVMIntPredicate rp = (in->binop == OP_IS) ? LLVMIntNE : LLVMIntEQ;
                result = LLVMBuildICmp(be->builder, rp, eq, zero, "refeq");
                break;
            }
            if (be->bounded &&
                (suru_type_is_map(in->a_type) ||
                 suru_type_is_set(in->a_type))) {
                LLVMValueRef eq;
                if (suru_type_is_map(in->a_type)) {
                    int kb = suru_type_key(in->a_type) == TYPE_BOOL ? 1 : 0;
                    int vb = suru_type_value(in->a_type) == TYPE_BOOL ? 1 : 0;
                    LLVMValueRef eqargs[4] = {
                        lhs, rhs,
                        LLVMConstInt(be->ty_i32, (unsigned long long)kb, 0),
                        LLVMConstInt(be->ty_i32, (unsigned long long)vb, 0)
                    };
                    eq = rt_call(be, "suru_bounded_map_equal", eqargs, 4, "eqm");
                } else {
                    int eb = suru_type_element(in->a_type) == TYPE_BOOL ? 1 : 0;
                    LLVMValueRef eqargs[3] = {
                        lhs, rhs,
                        LLVMConstInt(be->ty_i32, (unsigned long long)eb, 0)
                    };
                    eq = rt_call(be, "suru_bounded_set_equal", eqargs, 3, "eqs");
                }
                if (!eq) return 1;
                LLVMValueRef zero = LLVMConstInt(be->ty_i64, 0, 0);
                LLVMIntPredicate rp = (in->binop == OP_IS) ? LLVMIntNE : LLVMIntEQ;
                result = LLVMBuildICmp(be->builder, rp, eq, zero, "refeq");
                break;
            }
            if (suru_type_is_reference(in->a_type)) {
                int kc = 2;
                switch (suru_type_kind(in->a_type)) {
                    case SURU_TYPE_TEXT: kc = 2; break;
                    case SURU_TYPE_LIST: kc = 4; break;
                    case SURU_TYPE_MAP:  kc = 5; break;
                    case SURU_TYPE_SET:  kc = 6; break;
                    default: kc = 2; break;
                }
                LLVMValueRef eqargs[3] = {
                    LLVMConstInt(be->ty_i32, (unsigned long long)kc, 0), lhs, rhs
                };
                LLVMValueRef eq = rt_call(be, "suru_equal_ref", eqargs, 3, "eqv");
                if (!eq) return 1;
                LLVMValueRef zero = LLVMConstInt(be->ty_i64, 0, 0);
                LLVMIntPredicate rp = (in->binop == OP_IS) ? LLVMIntNE : LLVMIntEQ;
                result = LLVMBuildICmp(be->builder, rp, eq, zero, "refeq");
            } else {
                LLVMIntPredicate pred =
                    (in->binop == OP_IS) ? LLVMIntEQ : LLVMIntNE;
                result = LLVMBuildICmp(be->builder, pred, lhs, rhs, "eq");
            }
            /* Operand references are owned temporaries; release them. An
             * inline immediate is owned by this instruction instead. */
            if (suru_type_is_reference(in->a_type)) {
                rt_release(be, lhs);
                rt_release(be, rhs);
            }
            break;
        }
        default:
            return 1;
    }
    if (!result) return 1;
    temp_set(g, in->dest, result);
    return 0;
}

static int gen_instr(FnGen *g, const IrInstr *in) {
    Backend *be = g->be;
    switch (in->op) {
        case IR_CONST_I64: {
            LLVMValueRef v = LLVMConstInt(be->ty_i64, (unsigned long long)in->a_int, 0);
            temp_set(g, in->dest, v);
            return 0;
        }
        case IR_CONST_BOOL: {
            LLVMValueRef v = LLVMConstInt(be->ty_i1, in->a_bool ? 1 : 0, 0);
            temp_set(g, in->dest, v);
            return 0;
        }
        case IR_CONST_TEXT: {
            if (be->bounded) {
                LLVMValueRef desc = backend_btext_literal(be, in->a_text);
                temp_set(g, in->dest, desc);
                return 0;
            }
            LLVMValueRef cstr = LLVMBuildGlobalStringPtr(
                be->builder, in->a_text ? in->a_text : "", "textstr");
            LLVMValueRef arg[1] = { cstr };
            LLVMValueRef v = rt_call(be, "suru_text_from_cstr", arg, 1, "text");
            if (!v) return 1;
            temp_set(g, in->dest, v);
            return 0;
        }
        case IR_LOAD: {
            LLVMValueRef slot = var_alloca(g, llvm_type_of(be, in->a_type), in->target);
            LLVMValueRef v = LLVMBuildLoad2(be->builder,
                                            llvm_type_of(be, in->a_type),
                                            slot, "load");
            if (!be->bounded && suru_type_is_reference(in->a_type)) rt_retain(be, v);
            temp_set(g, in->dest, v);
            return 0;
        }
        case IR_STORE: {
            LLVMValueRef slot = var_alloca(g, llvm_type_of(be, in->a_type), in->target);
            LLVMValueRef v = temp_get(g, in->a_temp);
            if (!v) return 1;
            LLVMValueRef old = NULL;
            if (!be->bounded && suru_type_is_reference(in->a_type)) {
                old = LLVMBuildLoad2(be->builder, be->ty_ptr, slot, "old");
            }
            LLVMBuildStore(be->builder, v, slot); /* consumes temp ownership */
            if (old) rt_release(be, old);
            return 0;
        }
        case IR_BINOP:
            return gen_binop(g, in);
        case IR_UNOP: {
            int owned = 0;
            LLVMValueRef a = a_operand(g, in, &owned);
            if (!a) return 1;
            LLVMValueRef r;
            if (in->unop == OP_NOT) {
                LLVMValueRef one = LLVMConstInt(be->ty_i1, 1, 0);
                r = LLVMBuildXor(be->builder, a, one, "not");
            } else {
                LLVMValueRef zero = LLVMConstInt(be->ty_i64, 0, 0);
                r = LLVMBuildSub(be->builder, zero, a, "neg");
            }
            if (owned) rt_release(be, a);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_CALL: {
            /* Map IR entry fn to LLVM main for calls too (not used in
             * practice, but keep consistent). */
            const char *target = in->target;
            /* A user-declared function named `main` is emitted under the
               mangled LLVM name `main.1` (the native entry is `main`). */
            const char *llvm_target = strcmp(target, "main") == 0
                ? "main.1" : target;
            LLVMValueRef callee = LLVMGetNamedFunction(be->module, llvm_target);
            if (!callee) return 1;
            LLVMTypeRef callee_ty = fn_type_get(be, target);
            if (!callee_ty) return 1;
            /* build args from temps */
            int n = in->n_args;
            LLVMValueRef *args = NULL;
            if (n > 0) {
                args = (LLVMValueRef *)alloca((size_t)n * sizeof(LLVMValueRef));
                for (int i = 0; i < n; i++) {
                    LLVMValueRef a = temp_get(g, in->arg_temps[i]);
                    if (!a) { return 1; }
                    args[i] = a;
                }
            }
            /* Callee collection parameters own their references: retain
             * those arguments before the call, release the caller's
             * temporaries afterwards. Scalar arguments are untouched. */
            const IrFunction *sig = NULL;
            for (int fi = 0; be->ir_module && fi < be->ir_module->n_functions; fi++) {
                if (strcmp(be->ir_module->functions[fi].name, target) == 0) {
                    sig = &be->ir_module->functions[fi];
                    break;
                }
            }
            int *arg_is_collection = (int *)calloc((size_t)(n > 0 ? n : 1), sizeof(int));
            int bounded_text_ret = be->bounded && sig && bnd_ret_is_text(sig);
            if (sig && !be->bounded) {
                for (int i = 0; i < n && i < sig->n_params; i++) {
                    arg_is_collection[i] =
                        suru_type_is_reference(sig->params[i].type);
                }
            }
            for (int i = 0; i < n; i++) {
                if (arg_is_collection[i]) rt_retain(be, args[i]);
            }
            LLVMValueRef bout = NULL;
            if (bounded_text_ret) {
                bout = text_desc_alloca(g, "bret");
                if (!bout) { free(arg_is_collection); return 1; }
                LLVMValueRef *nargs = (LLVMValueRef *)alloca(
                    (size_t)(n + 1) * sizeof(LLVMValueRef));
                for (int i = 0; i < n; i++) nargs[i] = args[i];
                nargs[n] = bout;
                LLVMValueRef r = LLVMBuildCall2(be->builder, callee_ty, callee,
                                                nargs, (unsigned)n + 1, "");
                (void)r;
            } else {
                LLVMValueRef r = LLVMBuildCall2(be->builder, callee_ty, callee,
                                                args, n,
                                                in->dest >= 0 ? "call" : "");
                if (in->dest >= 0) temp_set(g, in->dest, r);
            }
            if (bounded_text_ret && in->dest >= 0)
                temp_set(g, in->dest, bout);
            for (int i = 0; i < n; i++) {
                if (arg_is_collection[i]) rt_release(be, args[i]);
            }
            free(arg_is_collection);
            return 0;
        }
        case IR_SHOW: {
            LLVMValueRef v = temp_get(g, in->a_temp);
            if (!v) return 1;
            if (be->bounded) {
                if (in->a_type == TYPE_TEXT) {
                    LLVMValueRef args[1] = { v };
                    if (!rt_call(be, "suru_bounded_show_text", args, 1, "")) return 1;
                    return 0;
                }
                if (in->a_type == TYPE_INT) {
                    LLVMValueRef args[1] = { v };
                    if (!rt_call(be, "suru_bounded_show_int", args, 1, "")) return 1;
                    return 0;
                }
                if (in->a_type == TYPE_BOOL) {
                    LLVMValueRef b = LLVMBuildZExt(be->builder, v, be->ty_i32, "showb");
                    LLVMValueRef args[1] = { b };
                    if (!rt_call(be, "suru_bounded_show_bool", args, 1, "")) return 1;
                    return 0;
                }
                return 1;
            }
            if (suru_type_is_reference(in->a_type)) {
                LLVMValueRef args[1] = { v };
                if (suru_type_is_map(in->a_type)) {
                    (void)rt_call(be, "suru_show_map", args, 1, "");
                } else if (suru_type_is_set(in->a_type)) {
                    (void)rt_call(be, "suru_show_set", args, 1, "");
                } else if (suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    (void)rt_call(be, "suru_show_text", args, 1, "");
                } else {
                    (void)rt_call(be, "suru_show_list", args, 1, "");
                }
                rt_release(be, v);
                return 0;
            }
            LLVMValueRef callee = NULL;
            LLVMTypeRef callee_ty = NULL;
            if (in->a_type == TYPE_INT) {
                callee = be->fn_show_int; callee_ty = be->ty_show_int_fn;
            } else if (in->a_type == TYPE_TEXT) {
                callee = be->fn_show_text; callee_ty = be->ty_show_text_fn;
            } else {
                callee = be->fn_show_bool; callee_ty = be->ty_show_bool_fn;
            }
            LLVMValueRef args[1] = { v };
            LLVMBuildCall2(be->builder, callee_ty, callee, args, 1, "");
            return 0;
        }
        case IR_LIST_MAKE: {
            SuruType elem = suru_type_element(in->dest_type);
            if (be->bounded) {
                if (!suru_type_is_list(in->dest_type)) return 1;
                if (elem == TYPE_TEXT) {
                    int cap = in->n_args > 8 ? in->n_args : 8;
                    if (cap > 1048576 || in->n_args < 0) return 1;
                    unsigned long long units =
                        (unsigned long long)cap * 5ULL + 2ULL;
                    if (units > 0x7fffffffULL) return 1;
                    char tnm[64];
                    snprintf(tnm, sizeof(tnm), "blist.%d", g->list_counter++);
                    LLVMValueRef storage = entry_array_alloca(
                        g, be->ty_i64, (unsigned)units, tnm);
                    LLVMValueRef zero = LLVMConstInt(be->ty_i64, 0, 0);
                    LLVMValueRef p0 = LLVMBuildGEP2(be->builder, be->ty_i64,
                                                    storage, &zero, 1, "bhd");
                    LLVMBuildStore(be->builder,
                        LLVMConstInt(be->ty_i64,
                                     (unsigned long long)in->n_args, 0), p0);
                    LLVMValueRef one = LLVMConstInt(be->ty_i64, 1, 0);
                    LLVMValueRef p1 = LLVMBuildGEP2(be->builder, be->ty_i64,
                                                    storage, &one, 1, "bcap");
                    LLVMBuildStore(be->builder,
                        LLVMConstInt(be->ty_i64,
                                     (unsigned long long)cap, 0), p1);
                    for (int a = 0; a < in->n_args; a++) {
                        LLVMValueRef v = temp_get(g, in->arg_temps[a]);
                        if (!v) return 1;
                        LLVMValueRef vidx = LLVMConstInt(be->ty_i64,
                            (unsigned long long)(2 + a * 5), 0);
                        LLVMValueRef slot = LLVMBuildGEP2(be->builder,
                            be->ty_i64, storage, &vidx, 1, "bdesc");
                        LLVMValueRef varg[1] = { v };
                        if (!rt_call(be, "suru_bounded_text_validate_full",
                                     varg, 1, ""))
                            return 1;
                        LLVMValueRef cargs[2] = { slot, v };
                        if (!rt_call(be, "suru_bounded_text_copy",
                                     cargs, 2, ""))
                            return 1;
                    }
                    temp_set(g, in->dest, storage);
                    return 0;
                }
                if (elem != TYPE_INT && elem != TYPE_BOOL)
                    return 1;
                int cap = in->n_args > 8 ? in->n_args : 8;
                if (cap > 1048576) return 1;
                char bnm[64];
                snprintf(bnm, sizeof(bnm), "blist.%d", g->list_counter++);
                LLVMValueRef storage = entry_array_alloca(
                    g, be->ty_i64, (unsigned)(cap + 2), bnm);
                LLVMValueRef zero = LLVMConstInt(be->ty_i64, 0, 0);
                LLVMValueRef p0 = LLVMBuildGEP2(be->builder, be->ty_i64, storage,
                                                &zero, 1, "bhd");
                LLVMBuildStore(be->builder,
                               LLVMConstInt(be->ty_i64, (unsigned long long)in->n_args, 0),
                               p0);
                LLVMValueRef one = LLVMConstInt(be->ty_i64, 1, 0);
                LLVMValueRef p1 = LLVMBuildGEP2(be->builder, be->ty_i64, storage,
                                                &one, 1, "bcap");
                LLVMBuildStore(be->builder,
                               LLVMConstInt(be->ty_i64, (unsigned long long)cap, 0), p1);
                for (int a = 0; a < in->n_args; a++) {
                    LLVMValueRef v = temp_get(g, in->arg_temps[a]);
                    if (!v) return 1;
                    if (elem == TYPE_BOOL)
                        v = LLVMBuildZExt(be->builder, v, be->ty_i64, "bzext");
                    LLVMValueRef idx = LLVMConstInt(be->ty_i64,
                        (unsigned long long)(a + 2), 0);
                    LLVMValueRef slot = LLVMBuildGEP2(be->builder, be->ty_i64,
                                                      storage, &idx, 1, "bdata");
                    LLVMBuildStore(be->builder, v, slot);
                }
                temp_set(g, in->dest, storage);
                return 0;
            }
            if (!suru_type_is_value(elem)) return 1;
            LLVMTypeRef elem_ty = (elem == TYPE_TEXT) ? be->ty_ptr : be->ty_i64;
            char nm[64];
            snprintf(nm, sizeof(nm), "listvals.%d", g->list_counter++);
            LLVMValueRef arr = entry_array_alloca(
                g, elem_ty, (unsigned)in->n_args, nm);
            for (int a = 0; a < in->n_args; a++) {
                LLVMValueRef v = temp_get(g, in->arg_temps[a]);
                if (!v) return 1;
                if (elem == TYPE_BOOL) {
                    v = LLVMBuildZExt(be->builder, v, be->ty_i64, "b");
                }
                LLVMValueRef idx = LLVMConstInt(be->ty_i64, (unsigned long long)a, 0);
                LLVMValueRef slot = LLVMBuildGEP2(
                    be->builder, elem_ty, arr, &idx, 1, "elem");
                LLVMBuildStore(be->builder, v, slot);
            }
            LLVMValueRef count = LLVMConstInt(be->ty_i64, (unsigned long long)in->n_args, 0);
            LLVMValueRef args[2] = { count, arr };
            LLVMValueRef callee;
            LLVMTypeRef callee_ty;
            if (suru_type_is_collection(elem)) {
                LLVMValueRef rkargs[3] = { rt_kind_const(be, elem), count, arr };
                LLVMValueRef r = rt_call(be, "suru_list_ref_kind", rkargs, 3, "list");
                if (!r) return 1;
                for (int a = 0; a < in->n_args; a++)
                    rt_release(be, temp_get(g, in->arg_temps[a]));
                temp_set(g, in->dest, r);
                return 0;
            }
            if (elem == TYPE_INT) {
                callee = be->fn_list_int; callee_ty = be->ty_list_int_fn;
            } else if (elem == TYPE_TEXT) {
                callee = be->fn_list_text; callee_ty = be->ty_list_text_fn;
            } else if (elem == TYPE_BOOL) {
                callee = be->fn_list_bool; callee_ty = be->ty_list_bool_fn;
            } else {
                return 1;
            }
            LLVMValueRef r = LLVMBuildCall2(
                be->builder, callee_ty, callee, args, 2, "list");
            if (suru_type_is_reference(elem)) {
                for (int a = 0; a < in->n_args; a++)
                    rt_release(be, temp_get(g, in->arg_temps[a]));
            }
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_LIST_AT: {
            LLVMValueRef listv = temp_get(g, in->a_temp);
            LLVMValueRef idx = temp_get(g, in->b_temp);
            if (!listv || !idx) return 1;
            if (be->bounded) {
                SuruType elem = suru_type_element(in->a_type);
                if (!suru_type_is_list(in->a_type) ||
                    in->dest_type != elem)
                    return 1;
                if (elem == TYPE_TEXT) {
                    LLVMValueRef out = text_desc_alloca(g, "blat");
                    LLVMValueRef barg[3] = { listv, idx, out };
                    if (!rt_call(be, "suru_bounded_list_text_at",
                                 barg, 3, ""))
                        return 1;
                    temp_set(g, in->dest, out);
                    return 0;
                }
                if (elem != TYPE_INT && elem != TYPE_BOOL) return 1;
                LLVMValueRef barg[2] = { listv, idx };
                const char *bfn = elem == TYPE_BOOL
                    ? "suru_bounded_list_bool_at"
                    : "suru_bounded_list_int_at";
                LLVMValueRef r = rt_call(be, bfn, barg, 2, "bat");
                if (!r) return 1;
                if (elem == TYPE_BOOL)
                    r = LLVMBuildTrunc(be->builder, r, be->ty_i1, "batb");
                temp_set(g, in->dest, r);
                return 0;
            }
            LLVMValueRef file = LLVMBuildGlobalStringPtr(
                be->builder, be->source_file ? be->source_file : "", "srcfile");
            LLVMValueRef line = LLVMConstInt(be->ty_i64, (unsigned long long)in->line, 0);
            LLVMValueRef args[4] = { listv, idx, file, line };
            LLVMValueRef callee;
            LLVMTypeRef callee_ty;
            if (in->dest_type == TYPE_INT) {
                callee = be->fn_list_at_int; callee_ty = be->ty_list_at_int_fn;
            } else if (in->dest_type == TYPE_TEXT) {
                callee = be->fn_list_at_text; callee_ty = be->ty_list_at_text_fn;
            } else if (in->dest_type == TYPE_BOOL) {
                callee = be->fn_list_at_bool; callee_ty = be->ty_list_at_bool_fn;
            } else if (suru_type_is_collection(in->dest_type)) {
                callee = be->fn_list_at_ref; callee_ty = be->ty_list_at_ref_fn;
            } else {
                return 1;
            }
            LLVMValueRef r = LLVMBuildCall2(
                be->builder, callee_ty, callee, args, 4, "at");
            if (in->dest_type == TYPE_BOOL) {
                r = LLVMBuildTrunc(be->builder, r, be->ty_i1, "elembool");
            }
            rt_release(be, listv);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_LIST_LEN: {
            LLVMValueRef listv = temp_get(g, in->a_temp);
            if (!listv) return 1;
            if (be->bounded) {
                if (in->a_type == TYPE_TEXT) {
                    LLVMValueRef barg[1] = { listv };
                    LLVMValueRef r = rt_call(be, "suru_bounded_text_len", barg, 1, "tlen");
                    if (!r) return 1;
                    temp_set(g, in->dest, r);
                    return 0;
                }
                if (suru_type_is_map(in->a_type) ||
                    suru_type_is_set(in->a_type)) {
                    const char *bfn = suru_type_is_map(in->a_type)
                        ? "suru_bounded_map_len"
                        : "suru_bounded_set_len";
                    LLVMValueRef barg[1] = { listv };
                    LLVMValueRef r = rt_call(be, bfn, barg, 1, "bcollen");
                    if (!r) return 1;
                    temp_set(g, in->dest, r);
                    return 0;
                }
                SuruType elem = suru_type_element(in->a_type);
                if (!suru_type_is_list(in->a_type)) return 1;
                const char *bfn;
                if (elem == TYPE_TEXT)
                    bfn = "suru_bounded_list_text_len";
                else if (elem == TYPE_BOOL)
                    bfn = "suru_bounded_list_bool_len";
                else if (elem == TYPE_INT)
                    bfn = "suru_bounded_list_int_len";
                else
                    return 1;
                LLVMValueRef barg[1] = { listv };
                LLVMValueRef r = rt_call(be, bfn, barg, 1, "blen");
                if (!r) return 1;
                temp_set(g, in->dest, r);
                return 0;
            }
            LLVMValueRef args[1] = { listv };
            LLVMValueRef r;
            if (suru_type_is_map(in->a_type)) {
                r = rt_call(be, "suru_map_length", args, 1, "len");
            } else if (suru_type_is_set(in->a_type)) {
                r = rt_call(be, "suru_set_length", args, 1, "len");
            } else if (suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                r = rt_call(be, "suru_text_length", args, 1, "len");
            } else {
                r = rt_call(be, "suru_list_length", args, 1, "len");
            }
            if (!r) return 1;
            rt_release(be, listv);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_MAP_MAKE: {
            SuruType kt = suru_type_key(in->dest_type);
            SuruType vt = suru_type_value(in->dest_type);
            if (be->bounded) {
                if (suru_type_key(in->dest_type) != TYPE_INT ||
                    (vt != TYPE_INT && vt != TYPE_BOOL)) return 1;
                int entries = in->n_args / 2;
                int cap = entries > 8 ? entries : 8;
                if (cap > 1048576 || entries < 0) return 1;
                char nm[64];
                snprintf(nm, sizeof(nm), "bmap.%d", g->list_counter++);
                LLVMValueRef storage = entry_array_alloca(
                    g, be->ty_i64, (unsigned)(2u + (unsigned)cap * 2u), nm);
                LLVMValueRef zero = LLVMConstInt(be->ty_i64, 0, 0);
                LLVMValueRef p0 = LLVMBuildGEP2(be->builder, be->ty_i64,
                                                storage, &zero, 1, "bh");
                LLVMBuildStore(be->builder, LLVMConstInt(be->ty_i64, 0, 0), p0);
                LLVMValueRef one = LLVMConstInt(be->ty_i64, 1, 0);
                LLVMValueRef p1 = LLVMBuildGEP2(be->builder, be->ty_i64,
                                                storage, &one, 1, "bc");
                LLVMBuildStore(be->builder, LLVMConstInt(
                                                  be->ty_i64,
                                                  (unsigned long long)cap, 0),
                               p1);
                int kb = 0, vb = (vt == TYPE_BOOL) ? 1 : 0;
                LLVMValueRef kbc = LLVMConstInt(be->ty_i32,
                                                (unsigned long long)kb, 0);
                LLVMValueRef vbc = LLVMConstInt(be->ty_i32,
                                                (unsigned long long)vb, 0);
                for (int i = 0; i + 1 < in->n_args; i += 2) {
                    LLVMValueRef key = temp_get(g, in->arg_temps[i]);
                    LLVMValueRef val = temp_get(g, in->arg_temps[i + 1]);
                    if (!key || !val) return 1;
                    if (vt == TYPE_BOOL)
                        val = LLVMBuildZExt(be->builder, val, be->ty_i64, "bv");
                    LLVMValueRef kargs[5] = { storage, key, kbc, val, vbc };
                    if (!rt_call(be, "suru_bounded_map_insert", kargs, 5, ""))
                        return 1;
                }
                temp_set(g, in->dest, storage);
                return 0;
            }
            LLVMValueRef empty_args[2] = { rt_kind_const(be, kt), rt_kind_const(be, vt) };
            LLVMValueRef map = rt_call(be, "suru_map_empty", empty_args, 2, "map");
            if (!map) return 1;
            for (int i = 0; i + 1 < in->n_args; i += 2) {
                LLVMValueRef key = temp_get(g, in->arg_temps[i]);
                LLVMValueRef val = temp_get(g, in->arg_temps[i + 1]);
                if (!key || !val) return 1;
                LLVMValueRef ki, ks, vi, vs;
                key_pair(be, key, kt, &ki, &ks);
                value_pair(be, val, vt, &vi, &vs);
                LLVMValueRef args[7] = {
                    map, ki, ks, vi, vs, src_file_ptr(g), line_const(g, in->line)
                };
                if (!rt_call(be, "suru_map_insert", args, 7, "")) return 1;
                if (suru_type_is_reference(kt)) rt_release(be, key);
                if (suru_type_is_reference(vt)) rt_release(be, val);
            }
            temp_set(g, in->dest, map);
            return 0;
        }
        case IR_MAP_CONTAINS: {
            LLVMValueRef mapv = temp_get(g, in->a_temp);
            LLVMValueRef key = temp_get(g, in->b_temp);
            if (!mapv || !key) return 1;
            if (be->bounded) {
                SuruType kt = suru_type_key(in->a_type);
                LLVMValueRef kv = key;
                if (kt == TYPE_BOOL)
                    kv = LLVMBuildZExt(be->builder, key, be->ty_i64, "kb");
                LLVMValueRef kbc = LLVMConstInt(
                    be->ty_i32,
                    (unsigned long long)(kt == TYPE_BOOL ? 1 : 0), 0);
                LLVMValueRef bargs[3] = { mapv, kv, kbc };
                LLVMValueRef r = rt_call(be, "suru_bounded_map_contains",
                                         bargs, 3, "bhas");
                if (!r) return 1;
                temp_set(g, in->dest,
                         LLVMBuildTrunc(be->builder, r, be->ty_i1, "hasb"));
                return 0;
            }
            SuruType kt = suru_type_key(in->a_type);
            LLVMValueRef ki, ks;
            key_pair(be, key, kt, &ki, &ks);
            LLVMValueRef args[3] = { mapv, ki, ks };
            LLVMValueRef r = rt_call(be, "suru_map_contains", args, 3, "has");
            if (!r) return 1;
            if (suru_type_is_reference(kt)) rt_release(be, key);
            rt_release(be, mapv);
            temp_set(g, in->dest, LLVMBuildTrunc(be->builder, r, be->ty_i1, "hasb"));
            return 0;
        }
        case IR_MAP_GET: {
            LLVMValueRef mapv = temp_get(g, in->a_temp);
            LLVMValueRef key = temp_get(g, in->b_temp);
            if (!mapv || !key) return 1;
            if (be->bounded) {
                SuruType kt = suru_type_key(in->a_type);
                SuruType vt = in->dest_type;
                LLVMValueRef kv = key;
                if (kt == TYPE_BOOL)
                    kv = LLVMBuildZExt(be->builder, key, be->ty_i64, "kb");
                LLVMValueRef kbc = LLVMConstInt(
                    be->ty_i32,
                    (unsigned long long)(kt == TYPE_BOOL ? 1 : 0), 0);
                LLVMValueRef bargs[3] = { mapv, kv, kbc };
                LLVMValueRef r = rt_call(be, "suru_bounded_map_get",
                                         bargs, 3, "bget");
                if (!r) return 1;
                if (vt == TYPE_BOOL)
                    r = LLVMBuildTrunc(be->builder, r, be->ty_i1, "mb");
                temp_set(g, in->dest, r);
                return 0;
            }
            SuruType kt = suru_type_key(in->a_type);
            SuruType vt = in->dest_type;
            LLVMValueRef ki, ks;
            key_pair(be, key, kt, &ki, &ks);
            LLVMValueRef out_i = scratch_alloca(g, be->ty_i64, "mgeti");
            LLVMValueRef out_s = scratch_alloca(g, be->ty_ptr, "mgets");
            LLVMValueRef args[7] = {
                mapv, ki, ks, out_i, out_s, src_file_ptr(g),
                line_const(g, in->line)
            };
            if (!rt_call(be, "suru_map_get", args, 7, "")) return 1;
            LLVMValueRef r;
            if (suru_type_is_reference(vt)) {
                r = LLVMBuildLoad2(be->builder, be->ty_ptr, out_s, "mget");
            } else {
                r = LLVMBuildLoad2(be->builder, be->ty_i64, out_i, "mget");
                if (vt == TYPE_BOOL) {
                    r = LLVMBuildTrunc(be->builder, r, be->ty_i1, "mb");
                }
            }
            if (suru_type_is_reference(kt)) rt_release(be, key);
            rt_release(be, mapv);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_SET_MAKE: {
            SuruType elem = suru_type_element(in->dest_type);
            if (be->bounded) {
                if (elem != TYPE_INT && elem != TYPE_BOOL) return 1;
                int cap = in->n_args > 8 ? in->n_args : 8;
                if (cap > 1048576 || in->n_args < 0) return 1;
                char nm[64];
                snprintf(nm, sizeof(nm), "bset.%d", g->list_counter++);
                LLVMValueRef storage = entry_array_alloca(
                    g, be->ty_i64, (unsigned)(cap + 2), nm);
                LLVMValueRef zero = LLVMConstInt(be->ty_i64, 0, 0);
                LLVMValueRef p0 = LLVMBuildGEP2(be->builder, be->ty_i64,
                                                storage, &zero, 1, "bh");
                LLVMBuildStore(be->builder, LLVMConstInt(be->ty_i64, 0, 0), p0);
                LLVMValueRef one = LLVMConstInt(be->ty_i64, 1, 0);
                LLVMValueRef p1 = LLVMBuildGEP2(be->builder, be->ty_i64,
                                                storage, &one, 1, "bc");
                LLVMBuildStore(be->builder, LLVMConstInt(
                                                  be->ty_i64,
                                                  (unsigned long long)cap, 0),
                               p1);
                int eb = (elem == TYPE_BOOL) ? 1 : 0;
                LLVMValueRef ebc = LLVMConstInt(be->ty_i32,
                                                (unsigned long long)eb, 0);
                for (int a = 0; a < in->n_args; a++) {
                    LLVMValueRef v = temp_get(g, in->arg_temps[a]);
                    if (!v) return 1;
                    if (elem == TYPE_BOOL)
                        v = LLVMBuildZExt(be->builder, v, be->ty_i64, "bv");
                    LLVMValueRef sargs[3] = { storage, v, ebc };
                    if (!rt_call(be, "suru_bounded_set_add", sargs, 3, ""))
                        return 1;
                }
                temp_set(g, in->dest, storage);
                return 0;
            }
            LLVMValueRef eargs[1] = { rt_kind_const(be, elem) };
            LLVMValueRef setv = rt_call(be, "suru_set_empty", eargs, 1, "set");
            if (!setv) return 1;
            for (int a = 0; a < in->n_args; a++) {
                LLVMValueRef v = temp_get(g, in->arg_temps[a]);
                if (!v) return 1;
                LLVMValueRef addargs[2] = { setv, as_rt_scalar(be, v, elem) };
                const char *fn = (elem == TYPE_TEXT) ? "suru_set_add_text"
                               : (suru_type_is_collection(elem) ? "suru_set_add_ref"
                               : (elem == TYPE_BOOL ? "suru_set_add_bool"
                                                    : "suru_set_add_int"));
                if (!rt_call(be, fn, addargs, 2, "")) return 1;
                if (suru_type_is_reference(elem)) rt_release(be, v);
            }
            temp_set(g, in->dest, setv);
            return 0;
        }
        case IR_SET_ADD:
        case IR_SET_DISCARD: {
            LLVMValueRef slot = var_alloca(
                g, llvm_type_of(be, in->a_type), in->target);
            LLVMValueRef setv = LLVMBuildLoad2(be->builder, be->ty_ptr, slot, "set");
            LLVMValueRef v = temp_get(g, in->a_temp);
            if (!v) return 1;
            SuruType elem = suru_type_element(in->a_type);
            if (be->bounded) {
                if (elem != TYPE_INT && elem != TYPE_BOOL) return 1;
                if (elem == TYPE_BOOL)
                    v = LLVMBuildZExt(be->builder, v, be->ty_i64, "bv");
                LLVMValueRef ebc = LLVMConstInt(
                    be->ty_i32,
                    (unsigned long long)(elem == TYPE_BOOL ? 1 : 0), 0);
                const char *bfn = in->op == IR_SET_ADD
                    ? "suru_bounded_set_add" : "suru_bounded_set_discard";
                LLVMValueRef bargs[3] = { setv, v, ebc };
                if (!rt_call(be, bfn, bargs, 3, "")) return 1;
                return 0;
            }
            LLVMValueRef args[2] = { setv, as_rt_scalar(be, v, elem) };
            const char *fn;
            if (elem == TYPE_TEXT)
                fn = in->op == IR_SET_ADD ? "suru_set_add_text" : "suru_set_discard_text";
            else if (suru_type_is_collection(elem))
                fn = in->op == IR_SET_ADD ? "suru_set_add_ref" : "suru_set_discard_ref";
            else if (elem == TYPE_BOOL)
                fn = in->op == IR_SET_ADD ? "suru_set_add_bool" : "suru_set_discard_bool";
            else
                fn = in->op == IR_SET_ADD ? "suru_set_add_int" : "suru_set_discard_int";
            if (!rt_call(be, fn, args, 2, "")) return 1;
            if (suru_type_is_reference(elem)) rt_release(be, v);
            return 0;
        }
        case IR_SET_CONTAINS: {
            LLVMValueRef setv = temp_get(g, in->a_temp);
            LLVMValueRef v = temp_get(g, in->b_temp);
            if (!setv || !v) return 1;
            SuruType elem = suru_type_element(in->a_type);
            if (be->bounded) {
                if (elem != TYPE_INT && elem != TYPE_BOOL) return 1;
                if (elem == TYPE_BOOL)
                    v = LLVMBuildZExt(be->builder, v, be->ty_i64, "bv");
                LLVMValueRef ebc = LLVMConstInt(
                    be->ty_i32,
                    (unsigned long long)(elem == TYPE_BOOL ? 1 : 0), 0);
                LLVMValueRef bargs[3] = { setv, v, ebc };
                LLVMValueRef r = rt_call(be, "suru_bounded_set_contains",
                                         bargs, 3, "bhas");
                if (!r) return 1;
                temp_set(g, in->dest,
                         LLVMBuildTrunc(be->builder, r, be->ty_i1, "hasb"));
                return 0;
            }
            LLVMValueRef args[2] = { setv, as_rt_scalar(be, v, elem) };
            const char *fn = (elem == TYPE_TEXT) ? "suru_set_contains_text"
                           : (suru_type_is_collection(elem) ? "suru_set_contains_ref"
                           : (elem == TYPE_BOOL ? "suru_set_contains_bool"
                                                : "suru_set_contains_int"));
            LLVMValueRef r = rt_call(be, fn, args, 2, "has");
            if (!r) return 1;
            if (suru_type_is_reference(elem)) rt_release(be, v);
            rt_release(be, setv);
            temp_set(g, in->dest, LLVMBuildTrunc(be->builder, r, be->ty_i1, "hasb"));
            return 0;
        }
        case IR_SET_UNION:
        case IR_SET_INTERSECTION:
        case IR_SET_DIFFERENCE: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            LLVMValueRef b = temp_get(g, in->b_temp);
            if (!a || !b) return 1;
            if (be->bounded) {
                long long ca = coll_temp_cap(g, in->a_temp, 0);
                long long cb = coll_temp_cap(g, in->b_temp, 0);
                long long out_cap = -1;
                if (in->op == IR_SET_UNION) out_cap = ca + cb;
                else if (in->op == IR_SET_INTERSECTION)
                    out_cap = ca < cb ? ca : cb;
                else out_cap = ca;
                if (ca < 0 || cb < 0 || out_cap < 0 || out_cap > 1048576)
                    return 1;
                int eb = suru_type_element(in->dest_type) == TYPE_BOOL ? 1 : 0;
                char nm[64];
                snprintf(nm, sizeof(nm), "bsalg.%d", g->list_counter++);
                LLVMValueRef storage = entry_array_alloca(
                    g, be->ty_i64, (unsigned)(out_cap + 2), nm);
                const char *bfn = in->op == IR_SET_UNION ? "suru_bounded_set_union"
                               : in->op == IR_SET_INTERSECTION
                                   ? "suru_bounded_set_intersection"
                                   : "suru_bounded_set_difference";
                LLVMValueRef ebc = LLVMConstInt(be->ty_i32,
                                                (unsigned long long)eb, 0);
                LLVMValueRef capv = LLVMConstInt(
                    be->ty_i64, (unsigned long long)out_cap, 0);
                LLVMValueRef bargs[5] = { storage, capv, ebc, a, b };
                if (!rt_call(be, bfn, bargs, 5, "")) return 1;
                temp_set(g, in->dest, storage);
                return 0;
            }
            const char *fn = in->op == IR_SET_UNION ? "suru_set_union"
                           : in->op == IR_SET_INTERSECTION ? "suru_set_intersection"
                                                           : "suru_set_difference";
            LLVMValueRef args[2] = { a, b };
            LLVMValueRef r = rt_call(be, fn, args, 2, "setop");
            if (!r) return 1;
            rt_release(be, a);
            rt_release(be, b);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_TEXT_AT: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            LLVMValueRef b = temp_get(g, in->b_temp);
            if (!a || !b) return 1;
            if (be->bounded) {
                char nm[64];
                snprintf(nm, sizeof(nm), "btext_view.%d", g->list_counter++);
                LLVMValueRef out = text_desc_alloca(g, nm);
                LLVMValueRef barg[3] = { a, b, out };
                if (!rt_call(be, "suru_bounded_text_at", barg, 3, "")) return 1;
                temp_set(g, in->dest, out);
                return 0;
            }
            LLVMValueRef args[4] = { a, b, src_file_ptr(g), line_const(g, in->line) };
            LLVMValueRef r = rt_call(be, "suru_text_at", args, 4, "tat");
            if (!r) return 1;
            rt_release(be, a);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_TEXT_GATHER: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            if (!a) return 1;
            LLVMValueRef args[1] = { a };
            LLVMValueRef r = rt_call(be, "suru_text_gather", args, 1, "tga");
            if (!r) return 1;
            rt_release(be, a);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_TEXT_READ: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            if (!a) return 1;
            LLVMValueRef args[3] = { a, src_file_ptr(g), line_const(g, in->line) };
            LLVMValueRef r = rt_call(be, "suru_text_read_file", args, 3, "trd");
            if (!r) return 1;
            rt_release(be, a);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_TEXT_BYTE_LEN: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            if (!a) return 1;
            if (be->bounded) {
                LLVMValueRef barg[1] = { a };
                LLVMValueRef r = rt_call(be, "suru_bounded_text_byte_len",
                                         barg, 1, "tbl");
                if (!r) return 1;
                temp_set(g, in->dest, r);
                return 0;
            }
            LLVMValueRef args[1] = { a };
            LLVMValueRef r = rt_call(be, "suru_text_byte_length", args, 1, "tbl");
            if (!r) return 1;
            rt_release(be, a);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_TEXT_CHAR_AT_BYTE: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            LLVMValueRef b = temp_get(g, in->b_temp);
            if (!a || !b) return 1;
            if (be->bounded) {
                char nm[64];
                snprintf(nm, sizeof(nm), "btext_ch.%d", g->list_counter++);
                LLVMValueRef out = text_desc_alloca(g, nm);
                LLVMValueRef barg[3] = { a, b, out };
                if (!rt_call(be, "suru_bounded_text_char_at_byte",
                             barg, 3, "")) return 1;
                temp_set(g, in->dest, out);
                return 0;
            }
            LLVMValueRef args[4] = { a, b, src_file_ptr(g), line_const(g, in->line) };
            LLVMValueRef r = rt_call(be, "suru_text_char_at_byte", args, 4, "tcb");
            if (!r) return 1;
            rt_release(be, a);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_TEXT_ADVANCE: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            LLVMValueRef b = temp_get(g, in->b_temp);
            if (!a || !b) return 1;
            if (be->bounded) {
                LLVMValueRef barg[2] = { a, b };
                LLVMValueRef r = rt_call(be, "suru_bounded_text_advance",
                                         barg, 2, "tad");
                if (!r) return 1;
                temp_set(g, in->dest, r);
                return 0;
            }
            LLVMValueRef args[2] = { a, b };
            LLVMValueRef r = rt_call(be, "suru_text_advance", args, 2, "tad");
            if (!r) return 1;
            rt_release(be, a);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_ARGS_COUNT: {
            LLVMValueRef r = rt_call(be, "suru_args_count", NULL, 0, "argc");
            if (!r) return 1;
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_ARG: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            if (!a) return 1;
            LLVMValueRef args[3] = { a, src_file_ptr(g), line_const(g, in->line) };
            LLVMValueRef r = rt_call(be, "suru_arg_text", args, 3, "arg");
            if (!r) return 1;
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_FAIL_WITH: {
            LLVMValueRef code = temp_get(g, in->a_temp);
            LLVMValueRef msg = temp_get(g, in->b_temp);
            if (!code || !msg) return 1;
            LLVMValueRef args[2] = { code, msg };
            if (!rt_call(be, "suru_fail_with", args, 2, "")) return 1;
            rt_release(be, msg);
            return 0;
        }
        case IR_FILE_EXISTS: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            if (!a) return 1;
            LLVMValueRef args[1] = { a };
            LLVMValueRef r = rt_call(be, "suru_file_exists", args, 1, "exists");
            if (!r) return 1;
            rt_release(be, a);
            temp_set(g, in->dest,
                     LLVMBuildTrunc(be->builder, r, be->ty_i1, "existsb"));
            return 0;
        }
        case IR_TEXT_CHAR_CODE: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            if (!a) return 1;
            LLVMValueRef args[3] = { a, src_file_ptr(g), line_const(g, in->line) };
            LLVMValueRef r = rt_call(be, "suru_char_code", args, 3, "charcode");
            if (!r) return 1;
            rt_release(be, a);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_GLOBAL_LOAD: {
            LLVMValueRef flag = NULL;
            const char *gname = NULL;
            LLVMValueRef storage = backend_global_storage(be, in->target, &flag, NULL,
                                                          &gname);
            if (!storage) return 1;
            if (!be->bounded) emit_global_guard(g, flag, gname, in->line);
            LLVMValueRef v = LLVMBuildLoad2(be->builder,
                                            llvm_type_of(be, in->dest_type),
                                            storage, "gload");
            if (!be->bounded && suru_type_is_reference(in->dest_type)) rt_retain(be, v);
            temp_set(g, in->dest, v);
            return 0;
        }
        case IR_GLOBAL_INIT: {
            LLVMValueRef flag = NULL;
            LLVMValueRef storage = backend_global_storage(be, in->target, &flag, NULL,
                                                          NULL);
            if (!storage) return 1;
            LLVMValueRef v = temp_get(g, in->a_temp);
            if (!v) return 1;
            /* A module-level declaration inside a loop re-executes its
             * initializer each iteration. The previous reference value must
             * be released or every iteration leaks it. The new value is held
             * by its temp, so releasing the old one is safe even when both
             * name the same object. */
            LLVMValueRef old = NULL;
            if (!be->bounded && suru_type_is_reference(in->a_type)) {
                old = LLVMBuildLoad2(be->builder, be->ty_ptr, storage, "gold");
            }
            LLVMBuildStore(be->builder, v, storage);
            LLVMBuildStore(be->builder, LLVMConstInt(be->ty_i1, 1, 0), flag);
            if (old) rt_release(be, old);
            return 0;
        }
        case IR_GLOBAL_STORE: {
            LLVMValueRef flag = NULL;
            int mutable_ = 0;
            const char *gname = NULL;
            LLVMValueRef storage = backend_global_storage(be, in->target, &flag,
                                                          &mutable_, &gname);
            if (!storage || !mutable_) return 1;
            if (!be->bounded) emit_global_guard(g, flag, gname, in->line);
            LLVMValueRef v = temp_get(g, in->a_temp);
            if (!v) return 1;
            LLVMValueRef old = NULL;
            if (!be->bounded && suru_type_is_reference(in->a_type)) {
                old = LLVMBuildLoad2(be->builder, be->ty_ptr, storage, "gold");
            }
            LLVMBuildStore(be->builder, v, storage);
            if (old) rt_release(be, old);
            return 0;
        }
        case IR_SET_SORTED:
        case IR_MAP_SORTED_KEYS: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            if (!a) return 1;
            if (be->bounded) {
                long long cap = coll_temp_cap(g, in->a_temp, 0);
                if (cap < 0 || cap > 1048576) return 1;
                char nm[64];
                snprintf(nm, sizeof(nm), "bsort.%d", g->list_counter++);
                LLVMValueRef storage = entry_array_alloca(
                    g, be->ty_i64, (unsigned)(cap + 2), nm);
                LLVMValueRef capv = LLVMConstInt(
                    be->ty_i64, (unsigned long long)cap, 0);
                if (in->op == IR_SET_SORTED) {
                    if (!suru_type_is_set(in->a_type)) return 1;
                    SuruType elem = suru_type_element(in->a_type);
                    if (elem != TYPE_INT && elem != TYPE_BOOL) return 1;
                    LLVMValueRef ebc = LLVMConstInt(
                        be->ty_i32,
                        (unsigned long long)(elem == TYPE_BOOL ? 1 : 0), 0);
                    LLVMValueRef bargs[4] = { a, ebc, storage, capv };
                    if (!rt_call(be, "suru_bounded_set_sorted", bargs, 4, ""))
                        return 1;
                    temp_set(g, in->dest, storage);
                    return 0;
                }
                if (!suru_type_is_map(in->a_type) ||
                    suru_type_key(in->a_type) != TYPE_INT)
                    return 1;
                SuruType vt = suru_type_value(in->a_type);
                if (vt != TYPE_INT && vt != TYPE_BOOL) return 1;
                LLVMValueRef kbc = LLVMConstInt(be->ty_i32, 0, 0);
                LLVMValueRef vbc = LLVMConstInt(
                    be->ty_i32, (unsigned long long)(vt == TYPE_BOOL ? 1 : 0),
                    0);
                LLVMValueRef bargs[5] = { a, kbc, vbc, storage, capv };
                if (!rt_call(be, "suru_bounded_map_sorted_keys", bargs, 5, ""))
                    return 1;
                temp_set(g, in->dest, storage);
                return 0;
            }
            LLVMValueRef args[1] = { a };
            const char *fn = in->op == IR_SET_SORTED ? "suru_set_sorted"
                                                     : "suru_map_sorted_keys";
            LLVMValueRef r = rt_call(be, fn, args, 1, "srt");
            if (!r) return 1;
            rt_release(be, a);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_TEXT_JOIN: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            LLVMValueRef b = temp_get(g, in->b_temp);
            if (!a || !b) return 1;
            if (be->bounded) {
                long long ba = text_temp_bound(g, in->a_temp, 0);
                long long bb = text_temp_bound(g, in->b_temp, 0);
                if (ba < 0 || bb < 0 || ba > 1048576 - bb) return 1;
                long long cap = ba + bb;
                char bnm[64], dnm[64];
                snprintf(bnm, sizeof(bnm), "btext_buf.%d", g->list_counter++);
                snprintf(dnm, sizeof(dnm), "btext_join.%d", g->list_counter++);
                LLVMValueRef buf = text_buf_alloca(g, cap, bnm);
                LLVMValueRef out = text_desc_alloca(g, dnm);
                LLVMValueRef capv = LLVMConstInt(be->ty_i64,
                                                 (unsigned long long)cap, 0);
                LLVMValueRef jargs[5] = { a, b, buf, capv, out };
                if (!rt_call(be, "suru_bounded_text_join", jargs, 5, "")) return 1;
                temp_set(g, in->dest, out);
                return 0;
            }
            LLVMValueRef args[2] = { a, b };
            LLVMValueRef r = rt_call(be, "suru_text_join", args, 2, "txt");
            if (!r) return 1;
            rt_release(be, a);
            rt_release(be, b);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_TEXT_OF: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            if (!a) return 1;
            LLVMValueRef r;
            if (be->bounded) {
                if (suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                    temp_set(g, in->dest, a);
                    return 0;
                }
                long long cap = (in->a_type == TYPE_BOOL) ? 5 : 20;
                char bnm[64], dnm[64];
                snprintf(bnm, sizeof(bnm), "btext_ofbuf.%d", g->list_counter++);
                snprintf(dnm, sizeof(dnm), "btext_of.%d", g->list_counter++);
                LLVMValueRef buf = text_buf_alloca(g, cap, bnm);
                LLVMValueRef out = text_desc_alloca(g, dnm);
                LLVMValueRef capv = LLVMConstInt(be->ty_i64,
                                                 (unsigned long long)cap, 0);
                LLVMValueRef val = a;
                if (in->a_type == TYPE_BOOL)
                    val = LLVMBuildZExt(be->builder, a, be->ty_i64, "btextbool");
                LLVMValueRef oargs[4] = { val, buf, capv, out };
                const char *fn = in->a_type == TYPE_BOOL
                    ? "suru_bounded_text_of_bool" : "suru_bounded_text_of_int";
                if (!rt_call(be, fn, oargs, 4, "")) return 1;
                temp_set(g, in->dest, out);
                return 0;
            }
            if (suru_type_kind(in->a_type) == SURU_TYPE_TEXT) {
                /* text_of(Text) copies via join with empty text */
                LLVMValueRef empty_args[1] = {
                    LLVMBuildGlobalStringPtr(be->builder, "", "empty")
                };
                LLVMValueRef empty = rt_call(be, "suru_text_from_cstr", empty_args, 1, "e");
                LLVMValueRef jargs[2] = { a, empty };
                r = rt_call(be, "suru_text_join", jargs, 2, "txt");
                rt_release(be, empty);
                rt_release(be, a);
            } else if (in->a_type == TYPE_BOOL) {
                LLVMValueRef z = LLVMBuildZExt(be->builder, a, be->ty_i32, "b32");
                LLVMValueRef args[1] = { z };
                r = rt_call(be, "suru_text_of_bool", args, 1, "txt");
            } else {
                LLVMValueRef args[1] = { a };
                r = rt_call(be, "suru_text_of_int", args, 1, "txt");
            }
            if (!r) return 1;
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_MAP_KEY_AT: {
            LLVMValueRef mapv = temp_get(g, in->a_temp);
            LLVMValueRef idx = temp_get(g, in->b_temp);
            if (!mapv || !idx) return 1;
            if (be->bounded) {
                LLVMValueRef bargs[2] = { mapv, idx };
                LLVMValueRef r = rt_call(be, "suru_bounded_map_key_at",
                                         bargs, 2, "bkey");
                if (!r) return 1;
                if (in->dest_type == TYPE_BOOL)
                    r = LLVMBuildTrunc(be->builder, r, be->ty_i1, "mkb");
                temp_set(g, in->dest, r);
                return 0;
            }
            LLVMValueRef out_i = scratch_alloca(g, be->ty_i64, "mkgi");
            LLVMValueRef out_s = scratch_alloca(g, be->ty_ptr, "mkgs");
            LLVMValueRef args[6] = { mapv, idx, out_i, out_s,
                                     src_file_ptr(g), line_const(g, in->line) };
            if (!rt_call(be, "suru_map_key_at", args, 6, "")) return 1;
            LLVMValueRef r;
            if (suru_type_is_reference(in->dest_type)) {
                r = LLVMBuildLoad2(be->builder, be->ty_ptr, out_s, "mkg");
            } else {
                r = LLVMBuildLoad2(be->builder, be->ty_i64, out_i, "mkg");
                if (in->dest_type == TYPE_BOOL)
                    r = LLVMBuildTrunc(be->builder, r, be->ty_i1, "mkb");
            }
            rt_release(be, mapv);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_SET_AT: {
            LLVMValueRef setv = temp_get(g, in->a_temp);
            LLVMValueRef idx = temp_get(g, in->b_temp);
            if (!setv || !idx) return 1;
            SuruType elem = suru_type_element(in->a_type);
            if (be->bounded) {
                if (elem != TYPE_INT && elem != TYPE_BOOL) return 1;
                LLVMValueRef bargs[2] = { setv, idx };
                LLVMValueRef r = rt_call(be, "suru_bounded_set_at",
                                         bargs, 2, "bsat");
                if (!r) return 1;
                if (elem == TYPE_BOOL)
                    r = LLVMBuildTrunc(be->builder, r, be->ty_i1, "sb");
                temp_set(g, in->dest, r);
                return 0;
            }
            LLVMValueRef args[4] = { setv, idx, src_file_ptr(g), line_const(g, in->line) };
            LLVMValueRef r;
            if (elem == TYPE_TEXT) {
                r = rt_call(be, "suru_set_at_text", args, 4, "sat");
            } else if (suru_type_is_collection(elem)) {
                r = rt_call(be, "suru_set_at_ref", args, 4, "sat");
            } else if (elem == TYPE_BOOL) {
                r = rt_call(be, "suru_set_at_bool", args, 4, "sat");
                if (r) r = LLVMBuildTrunc(be->builder, r, be->ty_i1, "sb");
            } else {
                r = rt_call(be, "suru_set_at_int", args, 4, "sat");
            }
            if (!r) return 1;
            rt_release(be, setv);
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_COLLECTION_DETACH: {
            if (be->bounded) return 0;
            LLVMValueRef slot = var_alloca(
                g, llvm_type_of(be, in->a_type), in->target);
            LLVMValueRef args[1] = { slot };
            if (!rt_call(be, "suru_prepare_mutation", args, 1, "uniq")) return 1;
            return 0;
        }
        case IR_COLLECTION_RELEASE: {
            if (be->bounded) return 0;
            LLVMValueRef slot = var_alloca(
                g, llvm_type_of(be, in->a_type), in->target);
            LLVMValueRef old = LLVMBuildLoad2(be->builder, be->ty_ptr, slot, "rel");
            rt_release(be, old);
            LLVMBuildStore(be->builder, LLVMConstPointerNull(be->ty_ptr), slot);
            return 0;
        }
        case IR_LIST_APPEND: {
            LLVMValueRef slot = var_alloca(
                g, llvm_type_of(be, in->a_type), in->target);
            LLVMValueRef listv = LLVMBuildLoad2(be->builder, be->ty_ptr, slot, "list");
            LLVMValueRef v = temp_get(g, in->a_temp);
            if (!v) return 1;
            if (be->bounded) {
                SuruType elem = suru_type_element(in->a_type);
                if (!suru_type_is_list(in->a_type)) return 1;
                if (elem == TYPE_TEXT) {
                    LLVMValueRef bargs[2] = { listv, v };
                    if (!rt_call(be, "suru_bounded_list_text_append",
                                 bargs, 2, ""))
                        return 1;
                    return 0;
                }
                if (elem != TYPE_INT && elem != TYPE_BOOL) return 1;
                if (elem == TYPE_BOOL)
                    v = LLVMBuildZExt(be->builder, v, be->ty_i64, "bzext");
                const char *bfn = elem == TYPE_BOOL
                    ? "suru_bounded_list_bool_append"
                    : "suru_bounded_list_int_append";
                LLVMValueRef bargs[2] = { listv, v };
                if (!rt_call(be, bfn, bargs, 2, "")) return 1;
                return 0;
            }
            SuruType elem = suru_type_element(in->a_type);
            LLVMValueRef args[2] = { listv, as_rt_scalar(be, v, elem) };
            const char *name = (elem == TYPE_TEXT) ? "suru_list_append_text"
                               : (elem == TYPE_BOOL ? "suru_list_append_bool"
                               : suru_type_is_collection(elem) ? "suru_list_append_ref"
                                                    : "suru_list_append_int");
            if (!rt_call(be, name, args, 2, "")) return 1;
            if (suru_type_is_reference(elem)) rt_release(be, v);
            return 0;
        }
        case IR_LIST_REPLACE: {
            LLVMValueRef slot = var_alloca(
                g, llvm_type_of(be, in->a_type), in->target);
            LLVMValueRef listv = LLVMBuildLoad2(be->builder, be->ty_ptr, slot, "list");
            LLVMValueRef idx = temp_get(g, in->a_temp);
            LLVMValueRef val = temp_get(g, in->b_temp);
            if (!idx || !val) return 1;
            if (be->bounded) {
                SuruType elem = suru_type_element(in->a_type);
                if (!suru_type_is_list(in->a_type)) return 1;
                if (elem == TYPE_TEXT) {
                    LLVMValueRef bargs[3] = { listv, idx, val };
                    if (!rt_call(be, "suru_bounded_list_text_replace",
                                 bargs, 3, ""))
                        return 1;
                    return 0;
                }
                if (elem != TYPE_INT && elem != TYPE_BOOL) return 1;
                if (elem == TYPE_BOOL)
                    val = LLVMBuildZExt(be->builder, val, be->ty_i64, "bzext");
                const char *bfn = elem == TYPE_BOOL
                    ? "suru_bounded_list_bool_replace"
                    : "suru_bounded_list_int_replace";
                LLVMValueRef bargs[3] = { listv, idx, val };
                if (!rt_call(be, bfn, bargs, 3, "")) return 1;
                return 0;
            }
            SuruType elem = suru_type_element(in->a_type);
            LLVMValueRef args[5] = {
                listv, idx, as_rt_scalar(be, val, elem),
                src_file_ptr(g), line_const(g, in->line)
            };
            const char *name = (elem == TYPE_TEXT) ? "suru_list_replace_text"
                               : (elem == TYPE_BOOL ? "suru_list_replace_bool"
                               : suru_type_is_collection(elem) ? "suru_list_replace_ref"
                                                    : "suru_list_replace_int");
            if (!rt_call(be, name, args, 5, "")) return 1;
            if (suru_type_is_reference(elem)) rt_release(be, val);
            return 0;
        }
        case IR_LIST_REMOVE: {
            LLVMValueRef slot = var_alloca(
                g, llvm_type_of(be, in->a_type), in->target);
            LLVMValueRef listv = LLVMBuildLoad2(be->builder, be->ty_ptr, slot, "list");
            LLVMValueRef idx = temp_get(g, in->a_temp);
            if (!idx) return 1;
            if (be->bounded) {
                SuruType elem = suru_type_element(in->a_type);
                if (!suru_type_is_list(in->a_type)) return 1;
                if (elem == TYPE_TEXT) {
                    LLVMValueRef bargs[2] = { listv, idx };
                    if (!rt_call(be, "suru_bounded_list_text_remove",
                                 bargs, 2, ""))
                        return 1;
                    return 0;
                }
                if (elem != TYPE_INT && elem != TYPE_BOOL) return 1;
                const char *bfn = elem == TYPE_BOOL
                    ? "suru_bounded_list_bool_remove"
                    : "suru_bounded_list_int_remove";
                LLVMValueRef bargs[2] = { listv, idx };
                if (!rt_call(be, bfn, bargs, 2, "")) return 1;
                return 0;
            }
            LLVMValueRef args[4] = {
                listv, idx, src_file_ptr(g), line_const(g, in->line)
            };
            if (!rt_call(be, "suru_list_remove", args, 4, "")) return 1;
            return 0;
        }
        case IR_MAP_INSERT:
        case IR_MAP_REPLACE: {
            LLVMValueRef slot = var_alloca(
                g, llvm_type_of(be, in->a_type), in->target);
            LLVMValueRef mapv = LLVMBuildLoad2(be->builder, be->ty_ptr, slot, "map");
            LLVMValueRef key = temp_get(g, in->a_temp);
            LLVMValueRef val = temp_get(g, in->b_temp);
            if (!key || !val) return 1;
            SuruType kt = suru_type_key(in->a_type);
            SuruType vt = suru_type_value(in->a_type);
            if (be->bounded) {
                if (kt != TYPE_INT ||
                    (vt != TYPE_INT && vt != TYPE_BOOL)) return 1;
                LLVMValueRef vv = val;
                if (vt == TYPE_BOOL)
                    vv = LLVMBuildZExt(be->builder, val, be->ty_i64, "vv");
                LLVMValueRef kbc = LLVMConstInt(be->ty_i32, 0, 0);
                LLVMValueRef vbc = LLVMConstInt(
                    be->ty_i32,
                    (unsigned long long)(vt == TYPE_BOOL ? 1 : 0), 0);
                LLVMValueRef bargs[5] = { mapv, key, kbc, vv, vbc };
                const char *bfn = in->op == IR_MAP_INSERT
                    ? "suru_bounded_map_insert"
                    : "suru_bounded_map_replace";
                if (!rt_call(be, bfn, bargs, 5, "")) return 1;
                return 0;
            }
            LLVMValueRef ki, ks, vi, vs;
            key_pair(be, key, kt, &ki, &ks);
            value_pair(be, val, vt, &vi, &vs);
            LLVMValueRef args[7] = {
                mapv, ki, ks, vi, vs, src_file_ptr(g), line_const(g, in->line)
            };
            const char *fn = (in->op == IR_MAP_INSERT) ? "suru_map_insert"
                                                       : "suru_map_replace";
            if (!rt_call(be, fn, args, 7, "")) return 1;
            if (suru_type_is_reference(kt)) rt_release(be, key);
            if (suru_type_is_reference(vt)) rt_release(be, val);
            return 0;
        }
        case IR_MAP_REMOVE: {
            LLVMValueRef slot = var_alloca(
                g, llvm_type_of(be, in->a_type), in->target);
            LLVMValueRef mapv = LLVMBuildLoad2(be->builder, be->ty_ptr, slot, "map");
            LLVMValueRef key = temp_get(g, in->a_temp);
            if (!key) return 1;
            SuruType kt = suru_type_key(in->a_type);
            if (be->bounded) {
                if (kt != TYPE_INT) return 1;
                LLVMValueRef kbc = LLVMConstInt(be->ty_i32, 0, 0);
                LLVMValueRef bargs[3] = { mapv, key, kbc };
                if (!rt_call(be, "suru_bounded_map_remove", bargs, 3, ""))
                    return 1;
                return 0;
            }
            LLVMValueRef ki, ks;
            key_pair(be, key, kt, &ki, &ks);
            LLVMValueRef args[5] = {
                mapv, ki, ks, src_file_ptr(g), line_const(g, in->line)
            };
            if (!rt_call(be, "suru_map_remove", args, 5, "")) return 1;
            if (suru_type_is_reference(kt)) rt_release(be, key);
            return 0;
        }
        case IR_BR: {
            LLVMBasicBlockRef found = NULL;
            for (int i = 0; i < g->fn->n_blocks; i++) {
                if (strcmp(g->fn->blocks[i].label, in->target) == 0) { found = g->blocks[i]; break; }
            }
            if (!found) return 1;
            LLVMBuildBr(be->builder, found);
            return 0;
        }
        case IR_BR_COND: {
            int owned = 0;
            LLVMValueRef cond = a_operand(g, in, &owned);
            LLVMBasicBlockRef t = NULL, f = NULL;
            for (int i = 0; i < g->fn->n_blocks; i++) {
                if (strcmp(g->fn->blocks[i].label, in->target) == 0) t = g->blocks[i];
                if (strcmp(g->fn->blocks[i].label, in->target2) == 0) f = g->blocks[i];
            }
            if (!cond || !t || !f) {
                if (owned) rt_release(be, cond);
                return 1;
            }
            if (owned) rt_release(be, cond);
            LLVMBuildCondBr(be->builder, cond, t, f);
            return 0;
        }
        case IR_UNREACHABLE: {
            LLVMBuildUnreachable(be->builder);
            return 0;
        }
        case IR_RET: {
            if (be->bounded && !g->is_main_entry &&
                bnd_ret_is_text(g->fn)) {
                if (in->a_temp < 0 || !g->btext_out) return 1;
                LLVMValueRef rv = temp_get(g, in->a_temp);
                if (!rv) return 1;
                LLVMValueRef cargs[2] = { g->btext_out, rv };
                if (!rt_call(be, "suru_bounded_text_copy", cargs, 2, ""))
                    return 1;
                LLVMBuildRetVoid(be->builder);
                return 0;
            }
            if (g->is_main_entry) {
                (void)rt_call(be, be->bounded ? "suru_bounded_runtime_shutdown"
                                              : "suru_runtime_shutdown",
                              NULL, 0, "");
                LLVMValueRef zero = LLVMConstInt(be->ty_i32, 0, 0);
                LLVMBuildRet(be->builder, zero);
            } else if (in->a_temp >= 0) {
                LLVMValueRef v = temp_get(g, in->a_temp);
                if (!v) return 1;
                LLVMBuildRet(be->builder, v);
            } else {
                LLVMBuildRetVoid(be->builder);
            }
            return 0;
        }
        default:
            return 1;
    }
}

static int gen_function(Backend *be, IrFunction *fn,
                        LLVMValueRef llvm_fn, int is_main_entry) {
    int n_blocks = fn->n_blocks;
    if (n_blocks == 0) return fail(be, "function has no blocks");

    FnGen g;
    memset(&g, 0, sizeof(g));
    g.be = be;
    g.fn = fn;
    g.is_main_entry = is_main_entry;
    g.blocks = (LLVMBasicBlockRef *)calloc((size_t)n_blocks, sizeof(LLVMBasicBlockRef));

    if (strcmp(fn->blocks[0].label, "entry") != 0) {
        free(g.blocks);
        return fail(be, "first IR block is not entry");
    }

    for (int i = 0; i < n_blocks; i++) {
        g.blocks[i] = LLVMAppendBasicBlock(llvm_fn, fn->blocks[i].label);
    }

    if (be->bounded && bnd_ret_is_text(fn)) {
        g.btext_out = LLVMGetParam(llvm_fn, (unsigned)fn->n_params);
    }

    /* Params: each becomes an alloca in entry initialized from the arg. */
    for (int p = 0; p < fn->n_params; p++) {
        LLVMTypeRef ty = llvm_type_of(be, fn->params[p].type);
        LLVMValueRef slot = var_alloca(&g, ty, fn->params[p].name);
        LLVMValueRef arg = LLVMGetParam(llvm_fn, (unsigned)p);
        LLVMBuilderRef eb = LLVMCreateBuilderInContext(be->ctx);
        /* store after the allocas at entry start — position at end of entry
           but before non-alloca instructions is complex; simplest: store the
           arg into the slot via the main builder when we reach entry. */
        /* We store during entry block codegen instead (below). */
        LLVMDisposeBuilder(eb);
        (void)slot; (void)arg;
    }

    /* Pre-create allocas for every variable slot. */
    for (int bi = 0; bi < n_blocks; bi++) {
        IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++) {
            IrInstr *in = &blk->instrs[k];
            if ((in->op == IR_LOAD || in->op == IR_STORE) && in->target) {
                var_alloca(&g, llvm_type_of(be, in->a_type), in->target);
            }
        }
    }

    int rc = 0;
    for (int bi = 0; bi < n_blocks && rc == 0; bi++) {
        IrBlock *blk = &fn->blocks[bi];
        LLVMPositionBuilderAtEnd(be->builder, g.blocks[bi]);

        /* On entry, initialize the runtime and parameter allocas. */
        if (bi == 0) {
            if (is_main_entry) {
                if (be->bounded) {
                    LLVMValueRef margs[2] = {
                        LLVMGetParam(llvm_fn, 0), LLVMGetParam(llvm_fn, 1)
                    };
                    (void)rt_call(be, "suru_bounded_runtime_init", margs, 2, "");
                } else {
                    (void)rt_call(be, "suru_runtime_init", NULL, 0, "");
                    LLVMValueRef margs[2] = {
                        LLVMGetParam(llvm_fn, 0), LLVMGetParam(llvm_fn, 1)
                    };
                    (void)rt_call(be, "suru_runtime_set_args", margs, 2, "");
                }
            }
            for (int p = 0; p < fn->n_params; p++) {
                LLVMValueRef slot = vmap_get(&g.vars, fn->params[p].name);
                LLVMValueRef arg = LLVMGetParam(llvm_fn, (unsigned)p);
                LLVMBuildStore(be->builder, arg, slot);
            }
        }

        for (int k = 0; k < blk->n_instrs; k++) {
            if (gen_instr(&g, &blk->instrs[k]) != 0) {
                char msg[256];
                snprintf(msg, sizeof(msg),
                         "code generation failed for IR op %d (line %d, target %s)",
                         (int)blk->instrs[k].op, blk->instrs[k].line,
                         blk->instrs[k].target ? blk->instrs[k].target : "-");
                fail(be, msg);
                rc = 1;
                break;
            }
        }

        LLVMValueRef term = LLVMGetBasicBlockTerminator(g.blocks[bi]);
        if (!term) {
            if (is_main_entry) {
                LLVMValueRef zero = LLVMConstInt(be->ty_i32, 0, 0);
                LLVMBuildRet(be->builder, zero);
            } else {
                LLVMBuildRetVoid(be->builder);
            }
        }
    }

    free(g.blocks);
    free(g.temps);
    vmap_free(&g.vars);
    return rc;
}

/* ------------------------------------------------------------------ */
/*  Module emission                                                     */
/* ------------------------------------------------------------------ */
int backend_emit_object(const IrModule *m, const char *object_path,
                        char *err_buf, size_t err_cap) {
    if (!m || m->n_functions == 0 || !object_path) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "invalid backend arguments");
        return 1;
    }

    LLVMInitializeNativeTarget();
    LLVMInitializeNativeAsmPrinter();

    Backend be;
    memset(&be, 0, sizeof(be));
    be.err_buf = err_buf;
    be.err_cap = err_cap;
    be.ctx = LLVMContextCreate();
    be.module = LLVMModuleCreateWithNameInContext("suru", be.ctx);
    be.builder = LLVMCreateBuilderInContext(be.ctx);

    be.ty_i64 = LLVMInt64TypeInContext(be.ctx);
    be.ty_i32 = LLVMInt32TypeInContext(be.ctx);
    be.ty_i1 = LLVMInt1TypeInContext(be.ctx);
    be.ty_void = LLVMVoidTypeInContext(be.ctx);
    be.ty_ptr = LLVMPointerTypeInContext(be.ctx, 0);
    be.bounded = m->bounded_mode;
    if (be.bounded) {
        LLVMTypeRef p_init[2] = { be.ty_i32, be.ty_ptr };
        LLVMTypeRef ty_init = LLVMFunctionType(be.ty_void, p_init, 2, 0);
        fn_type_put(&be, "suru_bounded_runtime_init", ty_init);
        LLVMAddFunction(be.module, "suru_bounded_runtime_init", ty_init);
        LLVMTypeRef ty_v0 = LLVMFunctionType(be.ty_void, NULL, 0, 0);
        fn_type_put(&be, "suru_bounded_runtime_shutdown", ty_v0);
        LLVMAddFunction(be.module, "suru_bounded_runtime_shutdown", ty_v0);
        LLVMTypeRef p_show_i[1] = { be.ty_i64 };
        LLVMTypeRef ty_show_i = LLVMFunctionType(be.ty_void, p_show_i, 1, 0);
        fn_type_put(&be, "suru_bounded_show_int", ty_show_i);
        LLVMAddFunction(be.module, "suru_bounded_show_int", ty_show_i);
        LLVMTypeRef p_show_b[1] = { be.ty_i32 };
        LLVMTypeRef ty_show_b = LLVMFunctionType(be.ty_void, p_show_b, 1, 0);
        fn_type_put(&be, "suru_bounded_show_bool", ty_show_b);
        LLVMAddFunction(be.module, "suru_bounded_show_bool", ty_show_b);
        LLVMTypeRef p_len[1] = { be.ty_ptr };
        LLVMTypeRef ty_len = LLVMFunctionType(be.ty_i64, p_len, 1, 0);
        fn_type_put(&be, "suru_bounded_list_int_len", ty_len);
        LLVMAddFunction(be.module, "suru_bounded_list_int_len", ty_len);
        LLVMTypeRef p_at[2] = { be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_at = LLVMFunctionType(be.ty_i64, p_at, 2, 0);
        fn_type_put(&be, "suru_bounded_list_int_at", ty_at);
        LLVMAddFunction(be.module, "suru_bounded_list_int_at", ty_at);
        LLVMTypeRef p_rep[3] = { be.ty_ptr, be.ty_i64, be.ty_i64 };
        LLVMTypeRef ty_rep = LLVMFunctionType(be.ty_void, p_rep, 3, 0);
        fn_type_put(&be, "suru_bounded_list_int_replace", ty_rep);
        LLVMAddFunction(be.module, "suru_bounded_list_int_replace", ty_rep);
        LLVMTypeRef p_app[2] = { be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_app = LLVMFunctionType(be.ty_void, p_app, 2, 0);
        fn_type_put(&be, "suru_bounded_list_int_append", ty_app);
        LLVMAddFunction(be.module, "suru_bounded_list_int_append", ty_app);
        fn_type_put(&be, "suru_bounded_list_int_remove", ty_app);
        LLVMAddFunction(be.module, "suru_bounded_list_int_remove", ty_app);
        fn_type_put(&be, "suru_bounded_list_bool_init", ty_init);
        LLVMAddFunction(be.module, "suru_bounded_list_bool_init", ty_init);
        fn_type_put(&be, "suru_bounded_list_bool_len", ty_len);
        LLVMAddFunction(be.module, "suru_bounded_list_bool_len", ty_len);
        fn_type_put(&be, "suru_bounded_list_bool_at", ty_at);
        LLVMAddFunction(be.module, "suru_bounded_list_bool_at", ty_at);
        fn_type_put(&be, "suru_bounded_list_bool_append", ty_app);
        LLVMAddFunction(be.module, "suru_bounded_list_bool_append", ty_app);
        fn_type_put(&be, "suru_bounded_list_bool_replace", ty_rep);
        LLVMAddFunction(be.module, "suru_bounded_list_bool_replace", ty_rep);
        fn_type_put(&be, "suru_bounded_list_bool_remove", ty_app);
        LLVMAddFunction(be.module, "suru_bounded_list_bool_remove", ty_app);
        LLVMTypeRef btext_types[5] = {
            be.ty_ptr, be.ty_i64, be.ty_i64, be.ty_i64, be.ty_i64
        };
        be.ty_btext = LLVMStructTypeInContext(be.ctx, btext_types, 5, 0);
        LLVMTypeRef p_one[1] = { be.ty_ptr };
        LLVMTypeRef ty_show_text = LLVMFunctionType(be.ty_void, p_one, 1, 0);
        fn_type_put(&be, "suru_bounded_show_text", ty_show_text);
        LLVMAddFunction(be.module, "suru_bounded_show_text", ty_show_text);
        LLVMTypeRef ty_tlen = LLVMFunctionType(be.ty_i64, p_one, 1, 0);
        fn_type_put(&be, "suru_bounded_text_len", ty_tlen);
        LLVMAddFunction(be.module, "suru_bounded_text_len", ty_tlen);
        fn_type_put(&be, "suru_bounded_text_byte_len", ty_tlen);
        LLVMAddFunction(be.module, "suru_bounded_text_byte_len", ty_tlen);
        LLVMTypeRef p_teq[2] = { be.ty_ptr, be.ty_ptr };
        LLVMTypeRef ty_teq = LLVMFunctionType(be.ty_i64, p_teq, 2, 0);
        fn_type_put(&be, "suru_bounded_text_equal", ty_teq);
        LLVMAddFunction(be.module, "suru_bounded_text_equal", ty_teq);
        LLVMTypeRef p_tadv[2] = { be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_tadv = LLVMFunctionType(be.ty_i64, p_tadv, 2, 0);
        fn_type_put(&be, "suru_bounded_text_advance", ty_tadv);
        LLVMAddFunction(be.module, "suru_bounded_text_advance", ty_tadv);
        LLVMTypeRef p_tat[3] = { be.ty_ptr, be.ty_i64, be.ty_ptr };
        LLVMTypeRef ty_tat = LLVMFunctionType(be.ty_void, p_tat, 3, 0);
        fn_type_put(&be, "suru_bounded_text_at", ty_tat);
        LLVMAddFunction(be.module, "suru_bounded_text_at", ty_tat);
        fn_type_put(&be, "suru_bounded_text_char_at_byte", ty_tat);
        LLVMAddFunction(be.module, "suru_bounded_text_char_at_byte", ty_tat);
        LLVMTypeRef p_tjoin[5] = { be.ty_ptr, be.ty_ptr, be.ty_ptr,
                                   be.ty_i64, be.ty_ptr };
        LLVMTypeRef ty_tjoin = LLVMFunctionType(be.ty_void, p_tjoin, 5, 0);
        fn_type_put(&be, "suru_bounded_text_join", ty_tjoin);
        LLVMAddFunction(be.module, "suru_bounded_text_join", ty_tjoin);
        LLVMTypeRef p_tof[4] = { be.ty_i64, be.ty_ptr, be.ty_i64, be.ty_ptr };
        LLVMTypeRef ty_tof = LLVMFunctionType(be.ty_void, p_tof, 4, 0);
        fn_type_put(&be, "suru_bounded_text_of_int", ty_tof);
        LLVMAddFunction(be.module, "suru_bounded_text_of_int", ty_tof);
        fn_type_put(&be, "suru_bounded_text_of_bool", ty_tof);
        LLVMAddFunction(be.module, "suru_bounded_text_of_bool", ty_tof);
        LLVMTypeRef p_tcopy[2] = { be.ty_ptr, be.ty_ptr };
        LLVMTypeRef ty_tcopy = LLVMFunctionType(be.ty_void, p_tcopy, 2, 0);
        fn_type_put(&be, "suru_bounded_text_copy", ty_tcopy);
        LLVMAddFunction(be.module, "suru_bounded_text_copy", ty_tcopy);
        fn_type_put(&be, "suru_bounded_text_validate_full", ty_show_text);
        LLVMAddFunction(be.module, "suru_bounded_text_validate_full", ty_show_text);
        fn_type_put(&be, "suru_bounded_list_text_len", ty_tlen);
        LLVMAddFunction(be.module, "suru_bounded_list_text_len", ty_tlen);
        fn_type_put(&be, "suru_bounded_list_text_at", ty_tat);
        LLVMAddFunction(be.module, "suru_bounded_list_text_at", ty_tat);
        fn_type_put(&be, "suru_bounded_list_text_append", ty_tcopy);
        LLVMAddFunction(be.module, "suru_bounded_list_text_append", ty_tcopy);
        fn_type_put(&be, "suru_bounded_list_text_replace", ty_tat);
        LLVMAddFunction(be.module, "suru_bounded_list_text_replace", ty_tat);
        LLVMTypeRef p_trem[2] = { be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_trem = LLVMFunctionType(be.ty_void, p_trem, 2, 0);
        fn_type_put(&be, "suru_bounded_list_text_remove", ty_trem);
        LLVMAddFunction(be.module, "suru_bounded_list_text_remove", ty_trem);
        fn_type_put(&be, "suru_bounded_list_text_equal", ty_teq);
        LLVMAddFunction(be.module, "suru_bounded_list_text_equal", ty_teq);

        /* Bounded Map/Set runtime declarations. */
        LLVMTypeRef p_map_init[4] = { be.ty_ptr, be.ty_i64, be.ty_i32, be.ty_i32 };
        LLVMTypeRef ty_map_init = LLVMFunctionType(be.ty_void, p_map_init, 4, 0);
        fn_type_put(&be, "suru_bounded_map_init", ty_map_init);
        LLVMAddFunction(be.module, "suru_bounded_map_init", ty_map_init);
        LLVMTypeRef p_map_len[1] = { be.ty_ptr };
        LLVMTypeRef ty_map_len = LLVMFunctionType(be.ty_i64, p_map_len, 1, 0);
        fn_type_put(&be, "suru_bounded_map_len", ty_map_len);
        LLVMAddFunction(be.module, "suru_bounded_map_len", ty_map_len);
        LLVMTypeRef p_map_lookup[3] = { be.ty_ptr, be.ty_i64, be.ty_i32 };
        LLVMTypeRef ty_map_lookup = LLVMFunctionType(be.ty_i64, p_map_lookup, 3, 0);
        fn_type_put(&be, "suru_bounded_map_contains", ty_map_lookup);
        LLVMAddFunction(be.module, "suru_bounded_map_contains", ty_map_lookup);
        fn_type_put(&be, "suru_bounded_map_get", ty_map_lookup);
        LLVMAddFunction(be.module, "suru_bounded_map_get", ty_map_lookup);
        LLVMTypeRef p_map_mut[5] = { be.ty_ptr, be.ty_i64, be.ty_i32,
                                     be.ty_i64, be.ty_i32 };
        LLVMTypeRef ty_map_mut = LLVMFunctionType(be.ty_void, p_map_mut, 5, 0);
        fn_type_put(&be, "suru_bounded_map_insert", ty_map_mut);
        LLVMAddFunction(be.module, "suru_bounded_map_insert", ty_map_mut);
        fn_type_put(&be, "suru_bounded_map_replace", ty_map_mut);
        LLVMAddFunction(be.module, "suru_bounded_map_replace", ty_map_mut);
        LLVMTypeRef p_map_remove[3] = { be.ty_ptr, be.ty_i64, be.ty_i32 };
        LLVMTypeRef ty_map_remove = LLVMFunctionType(be.ty_void, p_map_remove, 3, 0);
        fn_type_put(&be, "suru_bounded_map_remove", ty_map_remove);
        LLVMAddFunction(be.module, "suru_bounded_map_remove", ty_map_remove);
        LLVMTypeRef p_map_keyat[2] = { be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_map_keyat = LLVMFunctionType(be.ty_i64, p_map_keyat, 2, 0);
        fn_type_put(&be, "suru_bounded_map_key_at", ty_map_keyat);
        LLVMAddFunction(be.module, "suru_bounded_map_key_at", ty_map_keyat);
        LLVMTypeRef p_map_eq[4] = { be.ty_ptr, be.ty_ptr, be.ty_i32, be.ty_i32 };
        LLVMTypeRef ty_map_eq = LLVMFunctionType(be.ty_i64, p_map_eq, 4, 0);
        fn_type_put(&be, "suru_bounded_map_equal", ty_map_eq);
        LLVMAddFunction(be.module, "suru_bounded_map_equal", ty_map_eq);
        LLVMTypeRef p_set_init[3] = { be.ty_ptr, be.ty_i64, be.ty_i32 };
        LLVMTypeRef ty_set_init = LLVMFunctionType(be.ty_void, p_set_init, 3, 0);
        fn_type_put(&be, "suru_bounded_set_init", ty_set_init);
        LLVMAddFunction(be.module, "suru_bounded_set_init", ty_set_init);
        LLVMTypeRef p_set_len[1] = { be.ty_ptr };
        LLVMTypeRef ty_set_len = LLVMFunctionType(be.ty_i64, p_set_len, 1, 0);
        fn_type_put(&be, "suru_bounded_set_len", ty_set_len);
        LLVMAddFunction(be.module, "suru_bounded_set_len", ty_set_len);
        LLVMTypeRef p_set_lookup[3] = { be.ty_ptr, be.ty_i64, be.ty_i32 };
        LLVMTypeRef ty_set_lookup = LLVMFunctionType(be.ty_i64, p_set_lookup, 3, 0);
        fn_type_put(&be, "suru_bounded_set_contains", ty_set_lookup);
        LLVMAddFunction(be.module, "suru_bounded_set_contains", ty_set_lookup);
        LLVMTypeRef p_set_mut[3] = { be.ty_ptr, be.ty_i64, be.ty_i32 };
        LLVMTypeRef ty_set_mut = LLVMFunctionType(be.ty_void, p_set_mut, 3, 0);
        fn_type_put(&be, "suru_bounded_set_add", ty_set_mut);
        LLVMAddFunction(be.module, "suru_bounded_set_add", ty_set_mut);
        fn_type_put(&be, "suru_bounded_set_discard", ty_set_mut);
        LLVMAddFunction(be.module, "suru_bounded_set_discard", ty_set_mut);
        LLVMTypeRef p_set_at[2] = { be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_set_at = LLVMFunctionType(be.ty_i64, p_set_at, 2, 0);
        fn_type_put(&be, "suru_bounded_set_at", ty_set_at);
        LLVMAddFunction(be.module, "suru_bounded_set_at", ty_set_at);
        LLVMTypeRef p_set_eq[3] = { be.ty_ptr, be.ty_ptr, be.ty_i32 };
        LLVMTypeRef ty_set_eq = LLVMFunctionType(be.ty_i64, p_set_eq, 3, 0);
        fn_type_put(&be, "suru_bounded_set_equal", ty_set_eq);
        LLVMAddFunction(be.module, "suru_bounded_set_equal", ty_set_eq);
        LLVMTypeRef p_set_alg[5] = { be.ty_ptr, be.ty_i64, be.ty_i32,
                                     be.ty_ptr, be.ty_ptr };
        LLVMTypeRef ty_set_alg = LLVMFunctionType(be.ty_void, p_set_alg, 5, 0);
        fn_type_put(&be, "suru_bounded_set_union", ty_set_alg);
        LLVMAddFunction(be.module, "suru_bounded_set_union", ty_set_alg);
        fn_type_put(&be, "suru_bounded_set_intersection", ty_set_alg);
        LLVMAddFunction(be.module, "suru_bounded_set_intersection", ty_set_alg);
        fn_type_put(&be, "suru_bounded_set_difference", ty_set_alg);
        LLVMAddFunction(be.module, "suru_bounded_set_difference", ty_set_alg);
        LLVMTypeRef p_set_sorted[4] = { be.ty_ptr, be.ty_i32, be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_set_sorted = LLVMFunctionType(be.ty_void, p_set_sorted, 4, 0);
        fn_type_put(&be, "suru_bounded_set_sorted", ty_set_sorted);
        LLVMAddFunction(be.module, "suru_bounded_set_sorted", ty_set_sorted);
        LLVMTypeRef p_map_sorted[5] = { be.ty_ptr, be.ty_i32, be.ty_i32,
                                        be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_map_sorted = LLVMFunctionType(be.ty_void, p_map_sorted, 5, 0);
        fn_type_put(&be, "suru_bounded_map_sorted_keys", ty_map_sorted);
        LLVMAddFunction(be.module, "suru_bounded_map_sorted_keys", ty_map_sorted);

        be.btext_lits = NULL;
        be.n_btext_lits = 0;
    }

    /* Runtime declarations. */
    {
        LLVMTypeRef p1_i64[1] = { be.ty_i64 };
        be.ty_show_int_fn = LLVMFunctionType(be.ty_void, p1_i64, 1, 0);
        be.fn_show_int = LLVMAddFunction(be.module, SURU_RT_SHOW_INT, be.ty_show_int_fn);
        fn_type_put(&be, SURU_RT_SHOW_INT, be.ty_show_int_fn);
        LLVMTypeRef p1_ptr[1] = { be.ty_ptr };
        be.ty_show_text_fn = LLVMFunctionType(be.ty_void, p1_ptr, 1, 0);
        be.fn_show_text = LLVMAddFunction(be.module, SURU_RT_SHOW_TEXT, be.ty_show_text_fn);
        fn_type_put(&be, SURU_RT_SHOW_TEXT, be.ty_show_text_fn);
        LLVMTypeRef p1_i1[1] = { be.ty_i1 };
        be.ty_show_bool_fn = LLVMFunctionType(be.ty_void, p1_i1, 1, 0);
        be.fn_show_bool = LLVMAddFunction(be.module, SURU_RT_SHOW_BOOL, be.ty_show_bool_fn);
        fn_type_put(&be, SURU_RT_SHOW_BOOL, be.ty_show_bool_fn);
        LLVMTypeRef p2_ptr[2] = { be.ty_ptr, be.ty_ptr };
        be.ty_strcmp_fn = LLVMFunctionType(be.ty_i32, p2_ptr, 2, 0);
        be.fn_strcmp = LLVMAddFunction(be.module, "strcmp", be.ty_strcmp_fn);

        /* list runtime */
        LLVMTypeRef p1_ptr_l[1] = { be.ty_ptr };
        be.ty_show_list_fn = LLVMFunctionType(be.ty_void, p1_ptr_l, 1, 0);
        be.fn_show_list = LLVMAddFunction(be.module, "suru_show_list", be.ty_show_list_fn);
        fn_type_put(&be, "suru_show_list", be.ty_show_list_fn);

        LLVMTypeRef p_int_ctor[2] = { be.ty_i64, be.ty_ptr };
        be.ty_list_int_fn = LLVMFunctionType(be.ty_ptr, p_int_ctor, 2, 0);
        be.fn_list_int = LLVMAddFunction(be.module, "suru_list_int", be.ty_list_int_fn);
        be.ty_list_text_fn = LLVMFunctionType(be.ty_ptr, p_int_ctor, 2, 0);
        be.fn_list_text = LLVMAddFunction(be.module, "suru_list_text", be.ty_list_text_fn);
        be.ty_list_bool_fn = LLVMFunctionType(be.ty_ptr, p_int_ctor, 2, 0);
        be.fn_list_bool = LLVMAddFunction(be.module, "suru_list_bool", be.ty_list_bool_fn);

        LLVMTypeRef p_len[1] = { be.ty_ptr };
        be.ty_list_length_fn = LLVMFunctionType(be.ty_i64, p_len, 1, 0);
        be.fn_list_length = LLVMAddFunction(be.module, "suru_list_length", be.ty_list_length_fn);
        fn_type_put(&be, "suru_list_length", be.ty_list_length_fn);

        LLVMTypeRef p_at_int[4] = { be.ty_ptr, be.ty_i64, be.ty_ptr, be.ty_i64 };
        be.ty_list_at_int_fn = LLVMFunctionType(be.ty_i64, p_at_int, 4, 0);
        be.fn_list_at_int = LLVMAddFunction(be.module, "suru_list_at_int", be.ty_list_at_int_fn);
        be.ty_list_at_text_fn = LLVMFunctionType(be.ty_ptr, p_at_int, 4, 0);
        be.fn_list_at_text = LLVMAddFunction(be.module, "suru_list_at_text", be.ty_list_at_text_fn);
        be.ty_list_at_bool_fn = LLVMFunctionType(be.ty_i64, p_at_int, 4, 0);
        be.fn_list_at_bool = LLVMAddFunction(be.module, "suru_list_at_bool", be.ty_list_at_bool_fn);
        be.ty_list_at_ref_fn = LLVMFunctionType(be.ty_ptr, p_at_int, 4, 0);
        fn_type_put(&be, "suru_list_at_ref", be.ty_list_at_ref_fn);
        be.fn_list_at_ref = LLVMAddFunction(be.module, "suru_list_at_ref", be.ty_list_at_ref_fn);
    }

    be.source_file = m->source_file;
    be.ir_module = m;

    /* ---- 0.4 collection/ownership runtime ---- */
    {
        /* suru_retain(ptr), suru_release(ptr) */
        LLVMTypeRef p1[1] = { be.ty_ptr };
        LLVMTypeRef ty = LLVMFunctionType(be.ty_void, p1, 1, 0);
        fn_type_put(&be, "suru_retain", ty);
        LLVMAddFunction(be.module, "suru_retain", ty);
        fn_type_put(&be, "suru_release", ty);
        LLVMAddFunction(be.module, "suru_release", ty);
        /* suru_prepare_mutation(ptr) -> ptr */
        LLVMTypeRef ty_mut = LLVMFunctionType(be.ty_ptr, p1, 1, 0);
        fn_type_put(&be, "suru_prepare_mutation", ty_mut);
        LLVMAddFunction(be.module, "suru_prepare_mutation", ty_mut);
        /* process lifecycle */
        LLVMTypeRef ty_void0 = LLVMFunctionType(be.ty_void, NULL, 0, 0);
        fn_type_put(&be, "suru_runtime_init", ty_void0);
        LLVMAddFunction(be.module, "suru_runtime_init", ty_void0);
        fn_type_put(&be, "suru_runtime_shutdown", ty_void0);
        LLVMAddFunction(be.module, "suru_runtime_shutdown", ty_void0);
        /* Process arguments and fail_with (0.9). */
        {
            LLVMTypeRef p_setargs[2] = { be.ty_i32, be.ty_ptr };
            LLVMTypeRef ty_setargs = LLVMFunctionType(be.ty_void, p_setargs, 2, 0);
            fn_type_put(&be, "suru_runtime_set_args", ty_setargs);
            LLVMAddFunction(be.module, "suru_runtime_set_args", ty_setargs);
            LLVMTypeRef ty_argcount = LLVMFunctionType(be.ty_i64, NULL, 0, 0);
            fn_type_put(&be, "suru_args_count", ty_argcount);
            LLVMAddFunction(be.module, "suru_args_count", ty_argcount);
            LLVMTypeRef p_argtext[3] = { be.ty_i64, be.ty_ptr, be.ty_i64 };
            LLVMTypeRef ty_argtext = LLVMFunctionType(be.ty_ptr, p_argtext, 3, 0);
            fn_type_put(&be, "suru_arg_text", ty_argtext);
            LLVMAddFunction(be.module, "suru_arg_text", ty_argtext);
            LLVMTypeRef p_fail[2] = { be.ty_i64, be.ty_ptr };
            LLVMTypeRef ty_fail = LLVMFunctionType(be.ty_void, p_fail, 2, 0);
            fn_type_put(&be, "suru_fail_with", ty_fail);
            LLVMAddFunction(be.module, "suru_fail_with", ty_fail);
            LLVMTypeRef p_exists[1] = { be.ty_ptr };
            LLVMTypeRef ty_exists = LLVMFunctionType(be.ty_i64, p_exists, 1, 0);
            fn_type_put(&be, "suru_file_exists", ty_exists);
            LLVMAddFunction(be.module, "suru_file_exists", ty_exists);
            LLVMTypeRef p_char[3] = { be.ty_ptr, be.ty_ptr, be.ty_i64 };
            LLVMTypeRef ty_char = LLVMFunctionType(be.ty_i64, p_char, 3, 0);
            fn_type_put(&be, "suru_char_code", ty_char);
            LLVMAddFunction(be.module, "suru_char_code", ty_char);
        }
        /* map length / show map */
        LLVMTypeRef ty_len = LLVMFunctionType(be.ty_i64, p1, 1, 0);
        fn_type_put(&be, "suru_map_length", ty_len);
        LLVMAddFunction(be.module, "suru_map_length", ty_len);
        LLVMTypeRef ty_show = LLVMFunctionType(be.ty_void, p1, 1, 0);
        fn_type_put(&be, "suru_show_map", ty_show);
        LLVMAddFunction(be.module, "suru_show_map", ty_show);
        /* map empty(i32,i32) -> ptr */
        LLVMTypeRef p2_i32[2] = { be.ty_i32, be.ty_i32 };
        LLVMTypeRef ty_empty = LLVMFunctionType(be.ty_ptr, p2_i32, 2, 0);
        fn_type_put(&be, "suru_map_empty", ty_empty);
        LLVMAddFunction(be.module, "suru_map_empty", ty_empty);

        /* Set runtime (0.5) */
        {
            LLVMTypeRef p1[1] = { be.ty_i32 };
            LLVMTypeRef ty_empty = LLVMFunctionType(be.ty_ptr, p1, 1, 0);
            fn_type_put(&be, "suru_set_empty", ty_empty);
            LLVMAddFunction(be.module, "suru_set_empty", ty_empty);
            LLVMTypeRef p_len[1] = { be.ty_ptr };
            LLVMTypeRef ty_len = LLVMFunctionType(be.ty_i64, p_len, 1, 0);
            fn_type_put(&be, "suru_set_length", ty_len);
            LLVMAddFunction(be.module, "suru_set_length", ty_len);
            LLVMTypeRef ty_show = LLVMFunctionType(be.ty_void, p_len, 1, 0);
            fn_type_put(&be, "suru_show_set", ty_show);
            LLVMAddFunction(be.module, "suru_show_set", ty_show);
            LLVMTypeRef p_si[2] = { be.ty_ptr, be.ty_i64 };
            LLVMTypeRef ty_add_i = LLVMFunctionType(be.ty_void, p_si, 2, 0);
            fn_type_put(&be, "suru_set_add_int", ty_add_i);
            LLVMAddFunction(be.module, "suru_set_add_int", ty_add_i);
            fn_type_put(&be, "suru_set_add_bool", ty_add_i);
            LLVMAddFunction(be.module, "suru_set_add_bool", ty_add_i);
            fn_type_put(&be, "suru_set_discard_int", ty_add_i);
            LLVMAddFunction(be.module, "suru_set_discard_int", ty_add_i);
            fn_type_put(&be, "suru_set_discard_bool", ty_add_i);
            LLVMAddFunction(be.module, "suru_set_discard_bool", ty_add_i);
            LLVMTypeRef p_sp[2] = { be.ty_ptr, be.ty_ptr };
            LLVMTypeRef ty_add_p = LLVMFunctionType(be.ty_void, p_sp, 2, 0);
            fn_type_put(&be, "suru_set_add_text", ty_add_p);
            LLVMAddFunction(be.module, "suru_set_add_text", ty_add_p);
            fn_type_put(&be, "suru_set_add_ref", ty_add_p);
            LLVMAddFunction(be.module, "suru_set_add_ref", ty_add_p);
            fn_type_put(&be, "suru_set_discard_text", ty_add_p);
            LLVMAddFunction(be.module, "suru_set_discard_text", ty_add_p);
            fn_type_put(&be, "suru_set_discard_ref", ty_add_p);
            LLVMAddFunction(be.module, "suru_set_discard_ref", ty_add_p);
            LLVMTypeRef ty_has_i = LLVMFunctionType(be.ty_i64, p_si, 2, 0);
            fn_type_put(&be, "suru_set_contains_int", ty_has_i);
            LLVMAddFunction(be.module, "suru_set_contains_int", ty_has_i);
            fn_type_put(&be, "suru_set_contains_bool", ty_has_i);
            LLVMAddFunction(be.module, "suru_set_contains_bool", ty_has_i);
            LLVMTypeRef ty_has_p = LLVMFunctionType(be.ty_i64, p_sp, 2, 0);
            fn_type_put(&be, "suru_set_contains_text", ty_has_p);
            LLVMAddFunction(be.module, "suru_set_contains_text", ty_has_p);
            fn_type_put(&be, "suru_set_contains_ref", ty_has_p);
            LLVMAddFunction(be.module, "suru_set_contains_ref", ty_has_p);
            /* set algebra: (set, set) -> new set */
            LLVMTypeRef ty_alg = LLVMFunctionType(be.ty_ptr, p_sp, 2, 0);
            fn_type_put(&be, "suru_set_union", ty_alg);
            LLVMAddFunction(be.module, "suru_set_union", ty_alg);
            fn_type_put(&be, "suru_set_intersection", ty_alg);
            LLVMAddFunction(be.module, "suru_set_intersection", ty_alg);
            fn_type_put(&be, "suru_set_difference", ty_alg);
            LLVMAddFunction(be.module, "suru_set_difference", ty_alg);
            LLVMTypeRef p_at[4] = { be.ty_ptr, be.ty_i64, be.ty_ptr, be.ty_i64 };
            LLVMTypeRef ty_at_i = LLVMFunctionType(be.ty_i64, p_at, 4, 0);
            fn_type_put(&be, "suru_set_at_int", ty_at_i);
            LLVMAddFunction(be.module, "suru_set_at_int", ty_at_i);
            fn_type_put(&be, "suru_set_at_bool", ty_at_i);
            LLVMAddFunction(be.module, "suru_set_at_bool", ty_at_i);
            LLVMTypeRef ty_at_p = LLVMFunctionType(be.ty_ptr, p_at, 4, 0);
            fn_type_put(&be, "suru_set_at_text", ty_at_p);
            LLVMAddFunction(be.module, "suru_set_at_text", ty_at_p);
            fn_type_put(&be, "suru_set_at_ref", ty_at_p);
            LLVMAddFunction(be.module, "suru_set_at_ref", ty_at_p);
        }

        /* Text runtime (0.5) */
        LLVMTypeRef p1p[1] = { be.ty_ptr };
        LLVMTypeRef ty_from = LLVMFunctionType(be.ty_ptr, p1p, 1, 0);
        fn_type_put(&be, "suru_text_from_cstr", ty_from);
        LLVMAddFunction(be.module, "suru_text_from_cstr", ty_from);
        LLVMTypeRef p_rk[3] = { be.ty_i32, be.ty_i64, be.ty_ptr };
        LLVMTypeRef ty_rk = LLVMFunctionType(be.ty_ptr, p_rk, 3, 0);
        fn_type_put(&be, "suru_list_ref_kind", ty_rk);
        LLVMAddFunction(be.module, "suru_list_ref_kind", ty_rk);
        LLVMTypeRef p_join[2] = { be.ty_ptr, be.ty_ptr };
        LLVMTypeRef ty_join = LLVMFunctionType(be.ty_ptr, p_join, 2, 0);
        fn_type_put(&be, "suru_text_join", ty_join);
        LLVMAddFunction(be.module, "suru_text_join", ty_join);
        LLVMTypeRef ty_tof_i = LLVMFunctionType(be.ty_ptr, (LLVMTypeRef[]){ be.ty_i64 }, 1, 0);
        fn_type_put(&be, "suru_text_of_int", ty_tof_i);
        LLVMAddFunction(be.module, "suru_text_of_int", ty_tof_i);
        LLVMTypeRef ty_tof_b = LLVMFunctionType(be.ty_ptr, (LLVMTypeRef[]){ be.ty_i32 }, 1, 0);
        fn_type_put(&be, "suru_text_of_bool", ty_tof_b);
        LLVMAddFunction(be.module, "suru_text_of_bool", ty_tof_b);
        LLVMTypeRef ty_tlen = LLVMFunctionType(be.ty_i64, p1p, 1, 0);
        fn_type_put(&be, "suru_text_length", ty_tlen);
        LLVMAddFunction(be.module, "suru_text_length", ty_tlen);
        LLVMTypeRef p_tat[4] = { be.ty_ptr, be.ty_i64, be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_tat = LLVMFunctionType(be.ty_ptr, p_tat, 4, 0);
        fn_type_put(&be, "suru_text_at", ty_tat);
        LLVMAddFunction(be.module, "suru_text_at", ty_tat);
        LLVMTypeRef ty_tga = LLVMFunctionType(be.ty_ptr, p1p, 1, 0);
        fn_type_put(&be, "suru_text_gather", ty_tga);
        LLVMAddFunction(be.module, "suru_text_gather", ty_tga);
        LLVMTypeRef p_trd[3] = { be.ty_ptr, be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_trd = LLVMFunctionType(be.ty_ptr, p_trd, 3, 0);
        fn_type_put(&be, "suru_text_read_file", ty_trd);
        LLVMAddFunction(be.module, "suru_text_read_file", ty_trd);
        LLVMTypeRef ty_tbl = LLVMFunctionType(be.ty_i64, p1p, 1, 0);
        fn_type_put(&be, "suru_text_byte_length", ty_tbl);
        LLVMAddFunction(be.module, "suru_text_byte_length", ty_tbl);
        LLVMTypeRef p_tcb[4] = { be.ty_ptr, be.ty_i64, be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_tcb = LLVMFunctionType(be.ty_ptr, p_tcb, 4, 0);
        fn_type_put(&be, "suru_text_char_at_byte", ty_tcb);
        LLVMAddFunction(be.module, "suru_text_char_at_byte", ty_tcb);
        LLVMTypeRef p_tadv[2] = { be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_tadv = LLVMFunctionType(be.ty_i64, p_tadv, 2, 0);
        fn_type_put(&be, "suru_text_advance", ty_tadv);
        LLVMAddFunction(be.module, "suru_text_advance", ty_tadv);
        LLVMTypeRef p_gu[3] = { be.ty_ptr, be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_gu = LLVMFunctionType(be.ty_void, p_gu, 3, 0);
        fn_type_put(&be, "suru_global_uninitialized", ty_gu);
        LLVMAddFunction(be.module, "suru_global_uninitialized", ty_gu);
        LLVMTypeRef ty_srt = LLVMFunctionType(be.ty_ptr, p1p, 1, 0);
        fn_type_put(&be, "suru_set_sorted", ty_srt);
        LLVMAddFunction(be.module, "suru_set_sorted", ty_srt);
        fn_type_put(&be, "suru_map_sorted_keys", ty_srt);
        LLVMAddFunction(be.module, "suru_map_sorted_keys", ty_srt);
        LLVMTypeRef p_eq[3] = { be.ty_i32, be.ty_ptr, be.ty_ptr };
        LLVMTypeRef ty_eq = LLVMFunctionType(be.ty_i64, p_eq, 3, 0);
        fn_type_put(&be, "suru_equal_ref", ty_eq);
        LLVMAddFunction(be.module, "suru_equal_ref", ty_eq);

        /* map contains: (ptr, i64 key_i, ptr key_s) -> i64 */
        LLVMTypeRef p_contains[3] = { be.ty_ptr, be.ty_i64, be.ty_ptr };
        LLVMTypeRef ty_contains = LLVMFunctionType(be.ty_i64, p_contains, 3, 0);
        fn_type_put(&be, "suru_map_contains", ty_contains);
        LLVMAddFunction(be.module, "suru_map_contains", ty_contains);

        /* map get: (ptr, i64, ptr, ptr out_i, ptr out_s, ptr file, i64 line) */
        LLVMTypeRef p_get[7] = { be.ty_ptr, be.ty_i64, be.ty_ptr, be.ty_ptr,
                                 be.ty_ptr, be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_get = LLVMFunctionType(be.ty_void, p_get, 7, 0);
        fn_type_put(&be, "suru_map_get", ty_get);
        LLVMAddFunction(be.module, "suru_map_get", ty_get);

        /* insert/replace: (ptr, i64, ptr, i64, ptr, ptr, i64) */
        LLVMTypeRef p_put[7] = { be.ty_ptr, be.ty_i64, be.ty_ptr, be.ty_i64,
                                 be.ty_ptr, be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_put = LLVMFunctionType(be.ty_void, p_put, 7, 0);
        fn_type_put(&be, "suru_map_insert", ty_put);
        LLVMAddFunction(be.module, "suru_map_insert", ty_put);
        fn_type_put(&be, "suru_map_replace", ty_put);
        LLVMAddFunction(be.module, "suru_map_replace", ty_put);

        /* map key iteration: (ptr, i64, ptr out_i, ptr out_s, ptr, i64) */
        LLVMTypeRef p_keyat[6] = { be.ty_ptr, be.ty_i64, be.ty_ptr, be.ty_ptr,
                                   be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_keyat = LLVMFunctionType(be.ty_void, p_keyat, 6, 0);
        fn_type_put(&be, "suru_map_key_at", ty_keyat);
        LLVMAddFunction(be.module, "suru_map_key_at", ty_keyat);

        /* remove: (ptr, i64, ptr, ptr, i64) */
        LLVMTypeRef p_remove[5] = { be.ty_ptr, be.ty_i64, be.ty_ptr,
                                    be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_remove = LLVMFunctionType(be.ty_void, p_remove, 5, 0);
        fn_type_put(&be, "suru_map_remove", ty_remove);
        LLVMAddFunction(be.module, "suru_map_remove", ty_remove);

        /* list mutation */
        LLVMTypeRef p_app_i[2] = { be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_app = LLVMFunctionType(be.ty_void, p_app_i, 2, 0);
        fn_type_put(&be, "suru_list_append_int", ty_app);
        LLVMAddFunction(be.module, "suru_list_append_int", ty_app);
        fn_type_put(&be, "suru_list_append_bool", ty_app);
        LLVMAddFunction(be.module, "suru_list_append_bool", ty_app);
        LLVMTypeRef p_app_t[2] = { be.ty_ptr, be.ty_ptr };
        LLVMTypeRef ty_app_t = LLVMFunctionType(be.ty_void, p_app_t, 2, 0);
        fn_type_put(&be, "suru_list_append_text", ty_app_t);
        LLVMAddFunction(be.module, "suru_list_append_text", ty_app_t);
        fn_type_put(&be, "suru_list_append_ref", ty_app_t);
        LLVMAddFunction(be.module, "suru_list_append_ref", ty_app_t);

        LLVMTypeRef p_rep_i[5] = { be.ty_ptr, be.ty_i64, be.ty_i64, be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_rep_i = LLVMFunctionType(be.ty_void, p_rep_i, 5, 0);
        fn_type_put(&be, "suru_list_replace_int", ty_rep_i);
        LLVMAddFunction(be.module, "suru_list_replace_int", ty_rep_i);
        fn_type_put(&be, "suru_list_replace_bool", ty_rep_i);
        LLVMAddFunction(be.module, "suru_list_replace_bool", ty_rep_i);
        LLVMTypeRef p_rep_t[5] = { be.ty_ptr, be.ty_i64, be.ty_ptr, be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_rep_t = LLVMFunctionType(be.ty_void, p_rep_t, 5, 0);
        fn_type_put(&be, "suru_list_replace_text", ty_rep_t);
        LLVMAddFunction(be.module, "suru_list_replace_text", ty_rep_t);
        LLVMTypeRef p_rep_r[5] = { be.ty_ptr, be.ty_i64, be.ty_ptr, be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_rep_r = LLVMFunctionType(be.ty_void, p_rep_r, 5, 0);
        fn_type_put(&be, "suru_list_replace_ref", ty_rep_r);
        LLVMAddFunction(be.module, "suru_list_replace_ref", ty_rep_r);

        LLVMTypeRef p_rm[4] = { be.ty_ptr, be.ty_i64, be.ty_ptr, be.ty_i64 };
        LLVMTypeRef ty_rm = LLVMFunctionType(be.ty_void, p_rm, 4, 0);
        fn_type_put(&be, "suru_list_remove", ty_rm);
        LLVMAddFunction(be.module, "suru_list_remove", ty_rm);

    }

    /* Declare all SURU functions. The IR entry function becomes LLVM main. */
    int n_fns = m->n_functions;
    LLVMValueRef *llvm_fns = (LLVMValueRef *)calloc((size_t)n_fns, sizeof(LLVMValueRef));
    int *is_main = (int *)calloc((size_t)n_fns, sizeof(int));
    for (int i = 0; i < n_fns; i++) {
        IrFunction *fn = &m->functions[i];
        if (strcmp(fn->name, SURU_IR_ENTRY) == 0) {
            is_main[i] = 1;
            LLVMTypeRef main_params[2] = { be.ty_i32, be.ty_ptr };
            LLVMTypeRef ty = LLVMFunctionType(be.ty_i32, main_params, 2, 0);
            llvm_fns[i] = LLVMAddFunction(be.module, "main", ty);
            fn_type_put(&be, fn->name, ty);
        } else {
            /* build param types + ret type */
            int ret_text = be.bounded && bnd_ret_is_text(fn);
            unsigned nps = (unsigned)fn->n_params + (ret_text ? 1u : 0u);
            LLVMTypeRef *params = NULL;
            if (nps > 0) {
                params = (LLVMTypeRef *)malloc((size_t)nps * sizeof(LLVMTypeRef));
                for (int p = 0; p < fn->n_params; p++) {
                    params[p] = llvm_type_of(&be, fn->params[p].type);
                }
                if (ret_text) params[nps - 1] = be.ty_ptr;
            }
            LLVMTypeRef ret = ret_text ? be.ty_void
                                       : llvm_type_of(&be, fn->ret_type);
            if (!ret_text && fn->ret_type == TYPE_NOTHING) ret = be.ty_void;
            LLVMTypeRef ty = LLVMFunctionType(ret, params, nps, 0);
            free(params);
            /* `main` is an ordinary SURU identifier (0.2 spec); never let a
               user function collide with the native entry symbol. */
            const char *llvm_name = strcmp(fn->name, "main") == 0
                ? "main.1" : fn->name;
            llvm_fns[i] = LLVMAddFunction(be.module, llvm_name, ty);
            fn_type_put(&be, fn->name, ty);
        }
    }

    int rc = 0;
    for (int i = 0; i < n_fns && rc == 0; i++) {
        rc = gen_function(&be, &m->functions[i], llvm_fns[i], is_main[i]);
    }
    free(llvm_fns);
    free(is_main);

    if (rc != 0) {
        backend_free_btext_lits(&be);
        LLVMDisposeBuilder(be.builder);
        LLVMDisposeModule(be.module);
        LLVMContextDispose(be.ctx);
        return rc;
    }

    if (getenv("SURU_LLVM_DEBUG")) LLVMDumpModule(be.module);

    char *verr = NULL;
    if (LLVMVerifyModule(be.module, LLVMAbortProcessAction, &verr) != 0) {
        fail(&be, verr ? verr : "LLVM verification failed");
        if (verr) LLVMDisposeMessage(verr);
        backend_free_btext_lits(&be);
        LLVMDisposeBuilder(be.builder);
        LLVMDisposeModule(be.module);
        LLVMContextDispose(be.ctx);
        return 1;
    }

    LLVMTargetRef target = LLVMGetFirstTarget();
    if (!target) {
        fail(&be, "no LLVM target available");
        backend_free_btext_lits(&be);
        LLVMDisposeBuilder(be.builder);
        LLVMDisposeModule(be.module);
        LLVMContextDispose(be.ctx);
        return 1;
    }
    char *err_msg = NULL;
    LLVMTargetMachineRef tm = LLVMCreateTargetMachine(
        target, LLVMGetDefaultTargetTriple(), LLVMGetHostCPUName(),
        LLVMGetHostCPUFeatures(), LLVMCodeGenLevelDefault,
        LLVMRelocPIC, LLVMCodeModelDefault);
    if (!tm) {
        fail(&be, "failed to create target machine");
        backend_free_btext_lits(&be);
        LLVMDisposeBuilder(be.builder);
        LLVMDisposeModule(be.module);
        LLVMContextDispose(be.ctx);
        return 1;
    }
    if (LLVMTargetMachineEmitToFile(tm, be.module, object_path,
                                    LLVMObjectFile, &err_msg) != 0) {
        fail(&be, err_msg ? err_msg : "object emission failed");
        if (err_msg) LLVMDisposeMessage(err_msg);
        LLVMDisposeTargetMachine(tm);
        backend_free_btext_lits(&be);
        LLVMDisposeBuilder(be.builder);
        LLVMDisposeModule(be.module);
        LLVMContextDispose(be.ctx);
        return 1;
    }

    LLVMDisposeTargetMachine(tm);
    backend_free_btext_lits(&be);
    LLVMDisposeBuilder(be.builder);
    LLVMDisposeModule(be.module);
    LLVMContextDispose(be.ctx);
    return 0;
}
