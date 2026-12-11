/*
 * test_ir.c - IR lowering and verification tests (Milestone 5).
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

/* Full pipeline: parse -> analyze -> lower -> verify. Returns module or NULL.
 * Writes the verified module to *out_ir if non-NULL. */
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
    /* NOTE: ir borrows nothing from prog after lowering (all strings owned),
       so prog could be freed here; kept alive for simplicity. */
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

#define WRAP_MAIN(body) "craft main\n" body "finish craft\n"

static void test_constructs_lower_and_verify(void) {
    IrModule *m;

    /* output */
    m = full_pipeline("c_show_text.suru", WRAP_MAIN("    show text{hi}\n"));
    CHECK(m != NULL, "show text lowers+verifies");
    ir_free(m);

    m = full_pipeline("c_show_int.suru", WRAP_MAIN("    show 42\n"));
    CHECK(m != NULL, "show int lowers+verifies");
    ir_free(m);

    /* variables */
    m = full_pipeline("c_vars.suru", WRAP_MAIN(
        "    hold a as 5\n"
        "    vary b as a plus 1\n"
        "    set b to b times 2\n"
        "    show b\n"));
    CHECK(m != NULL, "hold/vary/set/load/store lowers+verifies");
    if (m) {
        /* find fn main */
        CHECK(m->n_functions == 1, "one function");
        int saw_store = 0, saw_load = 0, saw_binop = 0;
        for (int k = 0; k < m->functions[0].blocks[0].n_instrs; k++) {
            IrOp op = m->functions[0].blocks[0].instrs[k].op;
            if (op == IR_STORE) saw_store = 1;
            if (op == IR_LOAD) saw_load = 1;
            if (op == IR_BINOP) saw_binop = 1;
        }
        CHECK(saw_store, "has store");
        CHECK(saw_load, "has load");
        CHECK(saw_binop, "has binop");
    }
    ir_free(m);

    /* arithmetic + comparisons */
    m = full_pipeline("c_ops.suru", WRAP_MAIN(
        "    hold a as 10 divided by 3\n"
        "    hold b as 7 remainder of 2\n"
        "    hold c as a above b\n"
        "    hold d as a at most 9\n"
        "    hold e as minus a\n"
        "    show e\n"));
    CHECK(m != NULL, "all arithmetic/comparison/unary lower+verify");
    ir_free(m);

    /* choose */
    m = full_pipeline("c_choose.suru", WRAP_MAIN(
        "    hold age as 25\n"
        "    choose\n"
        "        when age above 18\n"
        "            show text{Adult}\n"
        "        when age below 18\n"
        "            show text{Teen}\n"
        "        otherwise\n"
        "            show text{Eighteen}\n"
        "    finish choose\n"));
    CHECK(m != NULL, "multi-arm choose lowers+verifies");
    if (m) {
        /* expect >= 5 blocks: entry, merge, 2 when bodies, test block */
        CHECK(m->functions[0].n_blocks >= 5, "choose created blocks");
    }
    ir_free(m);

    /* functions + calls */
    m = full_pipeline("c_fns.suru",
        "craft helper\n"
        "    show text{helper}\n"
        "finish craft\n"
        WRAP_MAIN("    invoke helper using\n"));
    CHECK(m != NULL, "functions and calls lower+verify");
    if (m) {
        CHECK(m->n_functions == 2, "two functions in module");
        int saw_call = 0;
        for (int k = 0; k < m->functions[1].blocks[0].n_instrs; k++) {
            if (m->functions[1].blocks[0].instrs[k].op == IR_CALL) saw_call = 1;
        }
        CHECK(saw_call, "call present in main");
    }
    ir_free(m);

    /* text equality + logic */
    m = full_pipeline("c_logic.suru", WRAP_MAIN(
        "    hold a as true\n"
        "    hold b as not a and false\n"
        "    hold c as a is true\n"
        "    hold d as a differs from false\n"
        "    show c\n"));
    CHECK(m != NULL, "logic/equality lower+verify");
    ir_free(m);
}

/* ------------------------------------------------------------------ */
/*  Direct verifier tests on hand-built modules                         */
/* ------------------------------------------------------------------ */
static IrModule *empty_module(void) {
    IrModule *m = (IrModule *)calloc(1, sizeof(IrModule));
    return m;
}

static IrFunction *add_fn(IrModule *m, const char *name) {
    m->functions = (IrFunction *)realloc(
        m->functions, (size_t)(m->n_functions + 1) * sizeof(IrFunction));
    IrFunction *fn = &m->functions[m->n_functions++];
    memset(fn, 0, sizeof(*fn));
    fn->name = (char *)malloc(strlen(name) + 1);
    strcpy(fn->name, name);
    return fn;
}

static IrBlock *add_block(IrFunction *fn, const char *label) {
    fn->blocks = (IrBlock *)realloc(
        fn->blocks, (size_t)(fn->n_blocks + 1) * sizeof(IrBlock));
    IrBlock *b = &fn->blocks[fn->n_blocks++];
    memset(b, 0, sizeof(*b));
    b->label = (char *)malloc(strlen(label) + 1);
    strcpy(b->label, label);
    return b;
}

static void add_instr(IrBlock *b, IrOp op) {
    b->instrs = (IrInstr *)realloc(
        b->instrs, (size_t)(b->n_instrs + 1) * sizeof(IrInstr));
    IrInstr *in = &b->instrs[b->n_instrs++];
    memset(in, 0, sizeof(*in));
    in->op = op;
    in->dest = -1;
    in->a_temp = -1;
    in->b_temp = -1;
}

static void test_verifier_rejections(void) {
    char *err = NULL;

    /* block without terminator */
    IrModule *m = empty_module();
    IrFunction *fn = add_fn(m, "main");
    add_block(fn, "entry");
    add_instr(&fn->blocks[0], IR_SHOW); /* no terminator */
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
