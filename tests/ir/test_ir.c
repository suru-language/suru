/*
 * test_ir.c - IR lowering and verification tests (0.2).
 * 1. Every supported construct lowers and verifies.
 * 2. Hand-built invalid IR modules are rejected by the verifier.
 */
#include "suru/parser.h"
#include "suru/semantic.h"
#include "suru/ir.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int failures = 0;
static int checks = 0;

#define CHECK(cond, msg) do { \
    checks++; \
    if (!(cond)) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

static char tmpdir[256];

static void make_tmpdir(void) {
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_ir_tests");
    mkdir("/tmp/kilo", 0755);
    mkdir(tmpdir, 0755);
}

static const char *write_fixture(const char *name, const char *content) {
    static char path[512];
    snprintf(path, sizeof(path), "%s/%s", tmpdir, name);
    FILE *f = fopen(path, "w");
    if (!f) { perror("fixture"); exit(1); }
    fputs(content, f);
    fclose(f);
    return path;
}

/* Full pipeline: parse -> analyze -> lower -> verify. */
static IrModule *full_pipeline(const char *name, const char *content) {
    const char *path = write_fixture(name, content);
    Parser *p = parser_open(path);
    if (!p) return NULL;
    AstNode *prog = parser_parse_program(p);
    parser_close(p);
    if (!prog) return NULL;

    SemAnalyzer *sa = sem_new(path);
    int ok = sem_analyze(sa, prog);
    sem_free(sa);
    if (!ok) { ast_free(prog); return NULL; }

    IrModule *ir = ir_lower(prog);
    if (!ir) { ast_free(prog); return NULL; }

    char *verr = NULL;
    int valid = ir_verify(ir, &verr);
    if (!valid) {
        fprintf(stderr, "verify failed for %s: %s\n", name, verr ? verr : "?");
        free(verr);
        ir_free(ir);
        ast_free(prog);
        return NULL;
    }
    free(verr);
    ast_free(prog);
    return ir;
}

static IrFunction *find_fn(IrModule *m, const char *name) {
    for (int i = 0; i < m->n_functions; i++) {
        if (strcmp(m->functions[i].name, name) == 0) return &m->functions[i];
    }
    return NULL;
}

static void test_constructs_lower_and_verify(void) {
    IrModule *m;

    m = full_pipeline("c_show_text.suru", "show text{hi}\n");
    CHECK(m != NULL, "show text lowers+verifies");
    ir_free(m);

    m = full_pipeline("c_show_int.suru", "show 42\n");
    CHECK(m != NULL, "show int lowers+verifies");
    ir_free(m);

    m = full_pipeline("c_vars.suru",
        "hold a as 5\n"
        "vary b as a plus 1\n"
        "set b to b times 2\n"
        "show b\n");
    CHECK(m != NULL, "hold/vary/set/load/store lowers+verifies");
    if (m) {
        IrFunction *entry = find_fn(m, "_suru_entry");
        CHECK(entry != NULL, "entry function present");
        if (entry) {
            int saw_store = 0, saw_load = 0, saw_binop = 0;
            for (int k = 0; k < entry->blocks[0].n_instrs; k++) {
                IrOp op = entry->blocks[0].instrs[k].op;
                if (op == IR_STORE) saw_store = 1;
                if (op == IR_LOAD) saw_load = 1;
                if (op == IR_BINOP) saw_binop = 1;
            }
            CHECK(saw_store, "has store");
            CHECK(saw_load, "has load");
            CHECK(saw_binop, "has binop");
        }
    }
    ir_free(m);

    m = full_pipeline("c_ops.suru",
        "hold a as 10 divided by 3\n"
        "hold b as 7 remainder of 2\n"
        "hold c as a above b\n"
        "hold d as a at most 9\n"
        "hold e as minus a\n"
        "show e\n");
    CHECK(m != NULL, "arithmetic/comparison/unary lower+verify");
    ir_free(m);

    m = full_pipeline("c_choose.suru",
        "hold age as 25\n"
        "choose\n"
        "    when age above 18\n"
        "        show text{Adult}\n"
        "    when age below 18\n"
        "        show text{Teen}\n"
        "    otherwise\n"
        "        show text{Eighteen}\n"
        "finish choose\n");
    CHECK(m != NULL, "multi-arm choose lowers+verifies");
    if (m) {
        IrFunction *entry = find_fn(m, "_suru_entry");
        CHECK(entry && entry->n_blocks >= 5, "choose created blocks");
    }
    ir_free(m);

    m = full_pipeline("c_fns.suru",
        "weave helper\n"
        "    show text{helper}\n"
        "finish weave\n"
        "invoke helper using\n");
    CHECK(m != NULL, "functions and calls lower+verify");
    if (m) {
        IrFunction *helper = find_fn(m, "helper");
        CHECK(helper != NULL, "helper function in module");
        if (helper) {
            CHECK(helper->n_params == 0, "helper has no params");
            CHECK(helper->ret_type == TYPE_NOTHING, "helper returns Nothing");
        }
        IrFunction *entry = find_fn(m, "_suru_entry");
        int saw_call = 0;
        if (entry) {
            for (int k = 0; k < entry->blocks[0].n_instrs; k++) {
                if (entry->blocks[0].instrs[k].op == IR_CALL) saw_call = 1;
            }
        }
        CHECK(saw_call, "call present in entry");
    }
    ir_free(m);

    m = full_pipeline("c_params.suru",
        "weave add taking a as Int, b as Int gives Int\n"
        "    give a plus b\n"
        "finish weave\n"
        "show invoke add using 1, 2\n");
    CHECK(m != NULL, "typed function lowers+verifies");
    if (m) {
        IrFunction *add = find_fn(m, "add");
        CHECK(add != NULL, "add function present");
        if (add) {
            CHECK(add->n_params == 2, "two params in IR");
            CHECK(add->ret_type == TYPE_INT, "returns Int in IR");
        }
    }
    ir_free(m);

    m = full_pipeline("c_loop.suru",
        "vary n as 0\n"
        "repeat while n below 3\n"
        "    show n\n"
        "    set n to n plus 1\n"
        "finish repeat\n");
    CHECK(m != NULL, "loop lowers+verifies");
    if (m) {
        IrFunction *entry = find_fn(m, "_suru_entry");
        CHECK(entry && entry->n_blocks >= 3, "loop created cond/body/exit blocks");
        if (entry) {
            int saw_back_edge = 0;
            for (int b = 0; b < entry->n_blocks; b++) {
                IrBlock *blk = &entry->blocks[b];
                if (blk->n_instrs == 0) continue;
                IrInstr *last = &blk->instrs[blk->n_instrs - 1];
                if (last->op == IR_BR && last->target &&
                    strstr(last->target, "loop_cond")) {
                    saw_back_edge = 1;
                }
            }
            CHECK(saw_back_edge, "loop back-edge to condition block");
        }
    }
    ir_free(m);
}

/* ------------------------------------------------------------------ */
/*  Direct verifier tests on hand-built modules                         */
/* ------------------------------------------------------------------ */
static IrModule *empty_module(void) {
    return (IrModule *)calloc(1, sizeof(IrModule));
}

static IrFunction *add_fn(IrModule *m, const char *name) {
    m->functions = (IrFunction *)realloc(
        m->functions, (size_t)(m->n_functions + 1) * sizeof(IrFunction));
    IrFunction *fn = &m->functions[m->n_functions++];
    memset(fn, 0, sizeof(*fn));
    fn->name = suru_strdup(name);
    fn->ret_type = TYPE_NOTHING;
    return fn;
}

static IrBlock *add_block(IrFunction *fn, const char *label) {
    fn->blocks = (IrBlock *)realloc(
        fn->blocks, (size_t)(fn->n_blocks + 1) * sizeof(IrBlock));
    IrBlock *b = &fn->blocks[fn->n_blocks++];
    memset(b, 0, sizeof(*b));
    b->label = suru_strdup(label);
    return b;
}

static IrInstr *add_instr(IrBlock *b, IrOp op) {
    b->instrs = (IrInstr *)realloc(
        b->instrs, (size_t)(b->n_instrs + 1) * sizeof(IrInstr));
    IrInstr *in = &b->instrs[b->n_instrs++];
    memset(in, 0, sizeof(*in));
    in->op = op;
    in->dest = -1;
    in->a_temp = -1;
    in->b_temp = -1;
    return in;
}

static void test_verifier_rejections(void) {
    char *err = NULL;

    /* block without terminator */
    IrModule *m = empty_module();
    IrFunction *fn = add_fn(m, "main");
    add_block(fn, "entry");
    add_instr(&fn->blocks[0], IR_SHOW);
    CHECK(ir_verify(m, &err) == 0, "block without terminator rejected");
    free(err); err = NULL;
    ir_free(m);

    /* branch to unknown label */
    m = empty_module();
    fn = add_fn(m, "main");
    IrBlock *b = add_block(fn, "entry");
    add_instr(b, IR_BR);
    b->instrs[0].target = suru_strdup("nowhere");
    CHECK(ir_verify(m, &err) == 0, "branch to unknown label rejected");
    free(err); err = NULL;
    ir_free(m);

    /* no entry block */
    m = empty_module();
    fn = add_fn(m, "main");
    b = add_block(fn, "start");
    add_instr(b, IR_RET);
    CHECK(ir_verify(m, &err) == 0, "missing entry block rejected");
    free(err); err = NULL;
    ir_free(m);

    /* call to unknown function */
    m = empty_module();
    fn = add_fn(m, "main");
    b = add_block(fn, "entry");
    add_instr(b, IR_CALL);
    b->instrs[0].target = suru_strdup("ghost");
    add_instr(b, IR_RET);
    CHECK(ir_verify(m, &err) == 0, "call to unknown function rejected");
    free(err); err = NULL;
    ir_free(m);

    /* arithmetic with non-int operands */
    m = empty_module();
    fn = add_fn(m, "main");
    b = add_block(fn, "entry");
    add_instr(b, IR_BINOP);
    b->instrs[0].binop = OP_PLUS;
    b->instrs[0].a_type = TYPE_TEXT;
    b->instrs[0].b_type = TYPE_INT;
    add_instr(b, IR_RET);
    CHECK(ir_verify(m, &err) == 0, "text plus int rejected by verifier");
    free(err); err = NULL;
    ir_free(m);

    /* conditional branch on non-bool */
    m = empty_module();
    fn = add_fn(m, "main");
    b = add_block(fn, "entry");
    add_instr(b, IR_BR_COND);
    b->instrs[0].a_type = TYPE_INT;
    b->instrs[0].target = suru_strdup("entry");
    b->instrs[0].target2 = suru_strdup("entry");
    add_instr(b, IR_RET);
    CHECK(ir_verify(m, &err) == 0, "cond branch on int rejected");
    free(err); err = NULL;
    ir_free(m);

    /* typed function with a bare ret */
    m = empty_module();
    fn = add_fn(m, "f");
    fn->ret_type = TYPE_INT;
    b = add_block(fn, "entry");
    add_instr(b, IR_RET);
    CHECK(ir_verify(m, &err) == 0, "typed function with bare ret rejected");
    free(err); err = NULL;
    ir_free(m);

    /* Nothing function returning a value */
    m = empty_module();
    fn = add_fn(m, "f");
    fn->ret_type = TYPE_NOTHING;
    b = add_block(fn, "entry");
    IrInstr *r = add_instr(b, IR_RET);
    r->a_temp = 0;
    r->a_type = TYPE_INT;
    CHECK(ir_verify(m, &err) == 0, "Nothing function returning a value rejected");
    free(err); err = NULL;
    ir_free(m);

    /* call arity mismatch */
    m = empty_module();
    IrFunction *callee = add_fn(m, "callee");
    callee->ret_type = TYPE_NOTHING;
    IrBlock *cb = add_block(callee, "entry");
    add_instr(cb, IR_RET);
    fn = add_fn(m, "main");
    b = add_block(fn, "entry");
    IrInstr *call = add_instr(b, IR_CALL);
    call->target = suru_strdup("callee");
    call->n_args = 2;
    call->arg_temps = (int *)calloc(2, sizeof(int));
    add_instr(b, IR_RET);
    CHECK(ir_verify(m, &err) == 0, "call arity mismatch rejected");
    free(err); err = NULL;
    ir_free(m);

    /* valid minimal module accepted */
    m = empty_module();
    fn = add_fn(m, "main");
    b = add_block(fn, "entry");
    add_instr(b, IR_RET);
    CHECK(ir_verify(m, &err) == 1, "minimal valid module accepted");
    free(err); err = NULL;
    ir_free(m);
}

int main(void) {
    make_tmpdir();
    test_constructs_lower_and_verify();
    test_verifier_rejections();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
