/*
 * test_optimizer.c - Optimizer unit tests (0.2 M5).
 * Inspects SURU IR before/after -O1 and verifies the frozen semantics:
 * wrapping arithmetic folds; div/mod by zero and Int64-min/-1 never fold.
 */
#include "suru/parser.h"
#include "suru/semantic.h"
#include "suru/ir.h"
#include "suru/optimizer.h"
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
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_opt_tests");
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

/* Parse -> analyze -> lower -> verify -> optimize(level) -> verify. */
static IrModule *opt_pipeline(const char *name, const char *content, int level) {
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
    ast_free(prog);
    if (!ir) return NULL;
    char *err = NULL;
    if (!ir_verify(ir, &err)) { free(err); ir_free(ir); return NULL; }
    free(err);
    if (!optimizer_run(ir, level, &err)) { free(err); ir_free(ir); return NULL; }
    free(err);
    if (!ir_verify(ir, &err)) {
        fprintf(stderr, "post-opt verify failed for %s: %s\n", name, err ? err : "?");
        free(err);
        ir_free(ir);
        return NULL;
    }
    free(err);
    return ir;
}

static IrFunction *find_fn(IrModule *m, const char *name) {
    for (int i = 0; i < m->n_functions; i++) {
        if (strcmp(m->functions[i].name, name) == 0) return &m->functions[i];
    }
    return NULL;
}

static int count_op(IrFunction *fn, IrOp op) {
    int n = 0;
    for (int b = 0; b < fn->n_blocks; b++) {
        for (int k = 0; k < fn->blocks[b].n_instrs; k++) {
            if (fn->blocks[b].instrs[k].op == op) n++;
        }
    }
    return n;
}

/* Is there a const.i64 with this value anywhere in the function? */
static int has_const_i64(IrFunction *fn, long value) {
    for (int b = 0; b < fn->n_blocks; b++) {
        for (int k = 0; k < fn->blocks[b].n_instrs; k++) {
            IrInstr *in = &fn->blocks[b].instrs[k];
            if (in->op == IR_CONST_I64 && in->a_int == value) return 1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
static void test_folding(void) {
    /* 2 plus 3 times 4 -> const 14, no binop remains */
    IrModule *m = opt_pipeline("fold.suru", "show 2 plus 3 times 4\n", 1);
    CHECK(m != NULL, "fold pipeline valid");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_BINOP) == 0, "all arithmetic folded");
        CHECK(e && has_const_i64(e, 14), "folded value is 14");
        ir_free(m);
    }

    /* wrapping: INT64_MAX plus 1 wraps to INT64_MIN */
    m = opt_pipeline("wrap.suru", "show 9223372036854775807 plus 1\n", 1);
    CHECK(m != NULL, "wrap pipeline valid");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && has_const_i64(e, (-9223372036854775807L - 1)),
              "wrapping add folded to INT64_MIN");
        ir_free(m);
    }

    /* subtraction wrap: 0 minus 1 = -1 */
    m = opt_pipeline("wrap2.suru", "show 0 minus 1\n", 1);
    CHECK(m != NULL, "sub-wrap valid");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && has_const_i64(e, -1), "0 minus 1 folded to -1");
        ir_free(m);
    }

    /* div by zero: must NOT fold */
    m = opt_pipeline("divzero.suru", "show 10 divided by 0\n", 1);
    CHECK(m != NULL, "div-by-zero program still valid IR");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_BINOP) == 1, "div by zero NOT folded");
        ir_free(m);
    }

    /* mod by zero: must NOT fold */
    m = opt_pipeline("modzero.suru", "show 10 remainder of 0\n", 1);
    CHECK(m != NULL, "mod-by-zero program still valid IR");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_BINOP) == 1, "mod by zero NOT folded");
        ir_free(m);
    }

    /* comparisons fold */
    m = opt_pipeline("cmp.suru", "show 5 above 3\n", 1);
    CHECK(m != NULL, "cmp pipeline valid");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_BINOP) == 0, "comparison folded");
        ir_free(m);
    }

    /* text equality folds */
    m = opt_pipeline("teq.suru", "show text{a} is text{a}\n", 1);
    CHECK(m != NULL, "text-eq pipeline valid");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_BINOP) == 1,
              "text equality is not folded (runtime objects)");
        ir_free(m);
    }
}

static void test_dead_code(void) {
    /* unused constants vanish at -O1, remain at -O0 */
    IrModule *m = opt_pipeline("dce0.suru",
        "hold x as 1 plus 2\nshow 9\n", 0);
    CHECK(m != NULL, "dce -O0 valid");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_BINOP) == 1, "-O0 keeps the binop");
        ir_free(m);
    }
    m = opt_pipeline("dce1.suru",
        "hold x as 1 plus 2\nshow 9\n", 1);
    CHECK(m != NULL, "dce -O1 valid");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_BINOP) == 0, "-O1 folds away the binop");
        ir_free(m);
    }
}

static void test_const_branch_and_unreachable(void) {
    IrModule *m = opt_pipeline("br.suru",
        "choose\n"
        "    when true\n"
        "        show text{yes}\n"
        "    otherwise\n"
        "        show text{no}\n"
        "finish choose\n", 1);
    CHECK(m != NULL, "const-branch pipeline valid");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_BR_COND) == 0, "const branch simplified");
        /* dead arm removed: only one show remains */
        CHECK(e && count_op(e, IR_SHOW) == 1, "unreachable arm removed");
        ir_free(m);
    }

    m = opt_pipeline("br2.suru",
        "choose\n"
        "    when false\n"
        "        show text{no}\n"
        "    otherwise\n"
        "        show text{yes}\n"
        "finish choose\n", 1);
    CHECK(m != NULL, "false-branch pipeline valid");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_BR_COND) == 0, "false const branch simplified");
        CHECK(e && count_op(e, IR_SHOW) == 1, "only the otherwise show remains");
        ir_free(m);
    }
}

static void test_o0_is_noop(void) {
    IrModule *m = opt_pipeline("o0.suru", "show 1 plus 2\n", 0);
    CHECK(m != NULL, "-O0 valid");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_BINOP) == 1, "-O0 does not fold");
        ir_free(m);
    }
}

static void test_lists_survive_optimization(void) {
    IrModule *m = opt_pipeline("listopt.suru",
        "hold xs as list{1 plus 2, 3}\n"
        "show xs at 0\n"
        "show invoke length using xs\n", 1);
    CHECK(m != NULL, "list program optimizes and re-verifies");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_LIST_MAKE) == 1, "list.make retained");
        CHECK(e && count_op(e, IR_LIST_AT) == 1, "list.at retained");
        CHECK(e && count_op(e, IR_LIST_LEN) == 1, "list.len retained");
        ir_free(m);
    }
}

static void test_constant_collection_folding(void) {
    IrModule *m = opt_pipeline("lenlist.suru",
        "show invoke length using list{1, 2, 3}\n", 1);
    CHECK(m != NULL, "list length folds and verifies");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_LIST_LEN) == 0, "list length folded");
        CHECK(e && has_const_i64(e, 3), "list length is 3");
        CHECK(e && count_op(e, IR_LIST_MAKE) == 1, "list.make retained");
        ir_free(m);
    }

    m = opt_pipeline("lentext.suru",
        "show invoke length using text{café}\n", 1);
    CHECK(m != NULL, "text length folds and verifies");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_LIST_LEN) == 0, "text length folded");
        CHECK(e && has_const_i64(e, 4), "text length counts code points");
        ir_free(m);
    }

    m = opt_pipeline("lennonconst.suru",
        "hold n as 2\nshow invoke length using list{n}\n", 1);
    CHECK(m != NULL, "non-constant list length valid");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_LIST_LEN) == 1, "non-constant length retained");
        ir_free(m);
    }

    m = opt_pipeline("setalg.suru",
        "show invoke union using set{1, 2}, set{2, 3}\n", 1);
    CHECK(m != NULL, "constant set union folds and verifies");
    if (m) {
        IrFunction *e = find_fn(m, "_suru_entry");
        CHECK(e && count_op(e, IR_SET_UNION) == 0, "set.union folded");
        CHECK(e && count_op(e, IR_SET_MAKE) == 3, "folded union is a set.make");
        ir_free(m);
    }
}

int main(void) {
    make_tmpdir();
    test_lists_survive_optimization();
    test_constant_collection_folding();
    test_folding();
    test_dead_code();
    test_const_branch_and_unreachable();
    test_o0_is_noop();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
