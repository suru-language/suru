/*
 * LLVM backend (Milestone 6). ALL LLVM usage lives in this file.
 *
 * Translates the verified SURU IR into an LLVM module and emits a native
 * object file for the host triple. The rest of the compiler never sees LLVM.
 *
 * Type mapping:
 *   Int  -> i64
 *   Text -> i8*  (pointing at a NUL-terminated global string)
 *   Bool -> i1
 * SURU functions are void(); SURU `main` becomes LLVM `main` (i32()).
 * Variables become allocas in the entry block.
 */
#include "suru/backend.h"
#include <llvm-c/Core.h>
#include <llvm-c/Analysis.h>
#include <llvm-c/Target.h>
#include <llvm-c/TargetMachine.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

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
    LLVMTypeRef ty_i8;
    LLVMTypeRef ty_i1;
    LLVMTypeRef ty_void;
    LLVMTypeRef ty_ptr;
    LLVMTypeRef ty_i32;

    LLVMValueRef fn_show_int;
    LLVMValueRef fn_show_text;
    LLVMValueRef fn_show_bool;
    LLVMValueRef fn_strcmp;
} Backend;

static int fail(Backend *b, const char *msg) {
    if (b->err_buf && b->err_cap > 0) {
        snprintf(b->err_buf, b->err_cap, "%s", msg);
    }
    return 1;
}

static LLVMTypeRef llvm_type_of(Backend *b, SuruType t) {
    switch (t) {
        case TYPE_INT:  return b->ty_i64;
        case TYPE_TEXT: return b->ty_ptr;
        case TYPE_BOOL: return b->ty_i1;
        default:        return b->ty_i64;
    }
}

static LLVMValueRef declare_fn(Backend *b, const char *name,
                               LLVMTypeRef ret, LLVMTypeRef *params, unsigned n) {
    LLVMTypeRef fn_ty = LLVMFunctionType(ret, params, n, 0);
    return LLVMAddFunction(b->module, name, fn_ty);
}

/* ------------------------------------------------------------------ */
/*  Function generation                                                 */
/* ------------------------------------------------------------------ */
typedef struct {
    Backend *be;
    IrFunction *fn;
    LLVMBasicBlockRef *blocks; /* parallel to fn->blocks */
    LLVMValueRef *temps;        /* temp_id -> value (grown) */
    int temps_cap;
    ValMap vars;                /* slot name -> alloca */
    int is_main;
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

/* Create an alloca for a variable slot at the start of the entry block. */
static LLVMValueRef var_alloca(FnGen *g, const char *name, SuruType ty) {
    LLVMValueRef existing = vmap_get(&g->vars, name);
    if (existing) return existing;

    Backend *be = g->be;
    LLVMBuilderRef entry_b = LLVMCreateBuilderInContext(be->ctx);
    LLVMBasicBlockRef entry = g->blocks[0];
    LLVMValueRef first = LLVMGetFirstInstruction(entry);
    if (first) {
        LLVMPositionBuilder(entry_b, entry, first);
    } else {
        LLVMPositionBuilderAtEnd(entry_b, entry);
    }
    LLVMValueRef slot = LLVMBuildAlloca(entry_b, llvm_type_of(be, ty), name);
    LLVMDisposeBuilder(entry_b);
    vmap_put(&g->vars, name, slot);
    return slot;
}

static LLVMBasicBlockRef gen_block_label(FnGen *g, const char *label) {
    for (int i = 0; i < g->fn->n_blocks; i++) {
        if (strcmp(g->fn->blocks[i].label, label) == 0) return g->blocks[i];
    }
    return NULL;
}

static int gen_instr(FnGen *g, const IrInstr *in);

static int gen_binop(FnGen *g, const IrInstr *in) {
    Backend *be = g->be;
    LLVMValueRef lhs = temp_get(g, in->a_temp);
    LLVMValueRef rhs = temp_get(g, in->b_temp);
    if (!lhs || !rhs) return 1;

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
            LLVMIntPredicate pred_ne =
                (in->binop == OP_IS) ? LLVMIntEQ : LLVMIntNE;
            if (in->a_type == TYPE_TEXT) {
                LLVMValueRef args[2] = { lhs, rhs };
                LLVMTypeRef strcmp_ty = LLVMGlobalGetValueType(be->fn_strcmp);
                LLVMValueRef cmp = LLVMBuildCall2(be->builder, strcmp_ty,
                                                  be->fn_strcmp, args, 2, "strcmp");
                LLVMValueRef zero = LLVMConstInt(be->ty_i32, 0, 0);
                result = LLVMBuildICmp(be->builder, pred_ne, cmp, zero, "texteq");
            } else {
                LLVMIntPredicate pred =
                    (in->binop == OP_IS) ? LLVMIntEQ : LLVMIntNE;
                result = LLVMBuildICmp(be->builder, pred, lhs, rhs, "eq");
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
            LLVMValueRef v = LLVMBuildGlobalStringPtr(
                be->builder, in->a_text ? in->a_text : "", "textstr");
            temp_set(g, in->dest, v);
            return 0;
        }
        case IR_LOAD: {
            LLVMValueRef slot = var_alloca(g, in->target, in->a_type);
            LLVMValueRef v = LLVMBuildLoad2(be->builder,
                                            llvm_type_of(be, in->a_type),
                                            slot, "load");
            temp_set(g, in->dest, v);
            return 0;
        }
        case IR_STORE: {
            LLVMValueRef slot = var_alloca(g, in->target, in->a_type);
            LLVMValueRef v = temp_get(g, in->a_temp);
            if (!v) return 1;
            LLVMBuildStore(be->builder, v, slot);
            return 0;
        }
        case IR_BINOP:
            return gen_binop(g, in);
        case IR_UNOP: {
            LLVMValueRef a = temp_get(g, in->a_temp);
            if (!a) return 1;
            LLVMValueRef r;
            if (in->unop == OP_NOT) {
                LLVMValueRef one = LLVMConstInt(be->ty_i1, 1, 0);
                r = LLVMBuildXor(be->builder, a, one, "not");
            } else {
                LLVMValueRef zero = LLVMConstInt(be->ty_i64, 0, 0);
                r = LLVMBuildSub(be->builder, zero, a, "neg");
            }
            temp_set(g, in->dest, r);
            return 0;
        }
        case IR_CALL: {
            LLVMValueRef callee = LLVMGetNamedFunction(be->module, in->target);
            if (!callee) return 1;
            LLVMTypeRef callee_ty = LLVMGlobalGetValueType(callee);
            LLVMBuildCall2(be->builder, callee_ty, callee, NULL, 0, "");
            return 0;
        }
        case IR_SHOW: {
            LLVMValueRef v = temp_get(g, in->a_temp);
            if (!v) return 1;
            LLVMValueRef callee = NULL;
            if (in->a_type == TYPE_INT) callee = be->fn_show_int;
            else if (in->a_type == TYPE_TEXT) callee = be->fn_show_text;
            else callee = be->fn_show_bool;
            LLVMValueRef args[1] = { v };
            LLVMTypeRef callee_ty = LLVMGlobalGetValueType(callee);
            LLVMBuildCall2(be->builder, callee_ty, callee, args, 1, "");
            return 0;
        }
        case IR_BR: {
            LLVMBasicBlockRef dst = gen_block_label(g, in->target);
            if (!dst) return 1;
            LLVMBuildBr(be->builder, dst);
            return 0;
        }
        case IR_BR_COND: {
            LLVMValueRef cond = temp_get(g, in->a_temp);
            LLVMBasicBlockRef t = gen_block_label(g, in->target);
            LLVMBasicBlockRef f = gen_block_label(g, in->target2);
            if (!cond || !t || !f) return 1;
            LLVMBuildCondBr(be->builder, cond, t, f);
            return 0;
        }
        case IR_RET: {
            if (g->is_main) {
                LLVMValueRef zero = LLVMConstInt(be->ty_i32, 0, 0);
                LLVMBuildRet(be->builder, zero);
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
                        LLVMValueRef llvm_fn, int is_main) {
    int n_blocks = fn->n_blocks;
    if (n_blocks == 0) return fail(be, "function has no blocks");

    FnGen g;
    memset(&g, 0, sizeof(g));
    g.be = be;
    g.fn = fn;
    g.is_main = is_main;
    g.blocks = (LLVMBasicBlockRef *)calloc((size_t)n_blocks, sizeof(LLVMBasicBlockRef));

    if (strcmp(fn->blocks[0].label, "entry") != 0) {
        free(g.blocks);
        return fail(be, "first IR block is not entry");
    }

    for (int i = 0; i < n_blocks; i++) {
        g.blocks[i] = LLVMAppendBasicBlock(llvm_fn, fn->blocks[i].label);
    }

    /* Pre-create allocas for every variable slot (entry block). */
    for (int bi = 0; bi < n_blocks; bi++) {
        IrBlock *blk = &fn->blocks[bi];
        for (int k = 0; k < blk->n_instrs; k++) {
            IrInstr *in = &blk->instrs[k];
            if ((in->op == IR_LOAD || in->op == IR_STORE) && in->target) {
                var_alloca(&g, in->target, in->a_type);
            }
        }
    }

    int rc = 0;
    for (int bi = 0; bi < n_blocks && rc == 0; bi++) {
        IrBlock *blk = &fn->blocks[bi];
        LLVMPositionBuilderAtEnd(be->builder, g.blocks[bi]);
        /* If block is empty except terminator, instrs still processed. */
        for (int k = 0; k < blk->n_instrs; k++) {
            if (gen_instr(&g, &blk->instrs[k]) != 0) {
                fail(be, "code generation failed for an instruction");
                rc = 1;
                break;
            }
        }
        /* Blocks the IR verifier accepted always end with a terminator;
           blocks without one (empty) get a ret to satisfy LLVM. */
        LLVMValueRef term = LLVMGetBasicBlockTerminator(g.blocks[bi]);
        if (!term) {
            if (is_main) {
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

    /* Initialize the native target (asm printer needed for object output). */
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
    be.ty_i8 = LLVMInt8TypeInContext(be.ctx);
    be.ty_i1 = LLVMInt1TypeInContext(be.ctx);
    be.ty_void = LLVMVoidTypeInContext(be.ctx);
    be.ty_ptr = LLVMPointerTypeInContext(be.ctx, 0);

    /* Runtime declarations. */
    {
        LLVMTypeRef p1_i64[1] = { be.ty_i64 };
        be.fn_show_int = declare_fn(&be, SURU_RT_SHOW_INT, be.ty_void, p1_i64, 1);
        LLVMTypeRef p1_ptr[1] = { be.ty_ptr };
        be.fn_show_text = declare_fn(&be, SURU_RT_SHOW_TEXT, be.ty_void, p1_ptr, 1);
        LLVMTypeRef p1_i1[1] = { be.ty_i1 };
        be.fn_show_bool = declare_fn(&be, SURU_RT_SHOW_BOOL, be.ty_void, p1_i1, 1);
        LLVMTypeRef p2_ptr[2] = { be.ty_ptr, be.ty_ptr };
        be.fn_strcmp = declare_fn(&be, "strcmp", be.ty_i32, p2_ptr, 2);
    }

    /* Declare all SURU functions first so calls resolve. */
    int n_fns = m->n_functions;
    LLVMValueRef *llvm_fns = (LLVMValueRef *)calloc((size_t)n_fns, sizeof(LLVMValueRef));
    int *is_main_arr = (int *)calloc((size_t)n_fns, sizeof(int));
    for (int i = 0; i < n_fns; i++) {
        IrFunction *fn = &m->functions[i];
        int is_main = (strcmp(fn->name, "main") == 0);
        is_main_arr[i] = is_main;
        if (is_main) {
            LLVMTypeRef ty = LLVMFunctionType(be.ty_i32, NULL, 0, 0);
            llvm_fns[i] = LLVMAddFunction(be.module, "main", ty);
            LLVMSetLinkage(llvm_fns[i], LLVMExternalLinkage);
        } else {
            LLVMTypeRef ty = LLVMFunctionType(be.ty_void, NULL, 0, 0);
            llvm_fns[i] = LLVMAddFunction(be.module, fn->name, ty);
            LLVMSetLinkage(llvm_fns[i], LLVMExternalLinkage);
        }
    }

    int rc = 0;
    for (int i = 0; i < n_fns && rc == 0; i++) {
        rc = gen_function(&be, &m->functions[i], llvm_fns[i], is_main_arr[i]);
    }
    free(llvm_fns);
    free(is_main_arr);

    if (rc != 0) {
        LLVMDisposeBuilder(be.builder);
        LLVMDisposeModule(be.module);
        LLVMContextDispose(be.ctx);
        return rc;
    }

    /* Verify the LLVM module. */
    char *verr = NULL;
    if (LLVMVerifyModule(be.module, LLVMAbortProcessAction, &verr) != 0) {
        fail(&be, verr ? verr : "LLVM verification failed");
        if (verr) LLVMDisposeMessage(verr);
        LLVMDisposeBuilder(be.builder);
        LLVMDisposeModule(be.module);
        LLVMContextDispose(be.ctx);
        return 1;
    }

    /* Emit native object. */
    LLVMTargetRef target = LLVMGetFirstTarget();
    if (!target) {
        fail(&be, "no LLVM target available");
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
        LLVMDisposeBuilder(be.builder);
        LLVMDisposeModule(be.module);
        LLVMContextDispose(be.ctx);
        return 1;
    }

    LLVMDisposeTargetMachine(tm);
    LLVMDisposeBuilder(be.builder);
    LLVMDisposeModule(be.module);
    LLVMContextDispose(be.ctx);
    return 0;
}
