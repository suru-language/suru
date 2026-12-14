/*
 * test_collections.c - SURU 0.4 collection semantics tests.
 * Covers typed empty collections, mutation rules (vary-only targets,
 * COW-neutral type rules), maps, and IR verification of the new ops.
 * Native execution and runtime errors live in the e2e suite.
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
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_collection_tests");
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

/* Full pipeline; returns 1 if valid through IR verification. */
static int pipeline(const char *name, const char *content, char *err,
                    size_t cap) {
    const char *path = write_fixture(name, content);
    if (err && cap) err[0] = '\0';
    Parser *p = parser_open(path);
    if (!p) { if (err && cap) snprintf(err, cap, "open failed"); return 0; }
    AstNode *prog = parser_parse_program(p);
    if (!prog) {
        if (err && cap) snprintf(err, cap, "%s", parser_error(p));
        parser_close(p);
        return 0;
    }
    parser_close(p);

    SemAnalyzer *sa = sem_new(path);
    int ok = sem_analyze(sa, prog);
    if (!ok && err && cap && sem_error_count(sa) > 0) {
        snprintf(err, cap, "%s", sem_error(sa, 0));
    }
    sem_free(sa);
    if (!ok) { ast_free(prog); return 0; }

    IrModule *ir = ir_lower(prog);
    if (!ir) {
        if (err && cap) snprintf(err, cap, "IR lowering failed");
        ast_free(prog);
        return 0;
    }
    char *verr = NULL;
    if (!ir_verify(ir, &verr)) {
        if (err && cap) snprintf(err, cap, "%s", verr ? verr : "IR verify failed");
        free(verr);
        ir_free(ir);
        ast_free(prog);
        return 0;
    }
    free(verr);
    ir_free(ir);
    ast_free(prog);
    return 1;
}

static int accepted(const char *name, const char *content) {
    char err[256];
    int ok = pipeline(name, content, err, sizeof(err));
    if (!ok) fprintf(stderr, "  (rejected: %s)\n", err);
    return ok;
}

static int rejected(const char *name, const char *content, const char *needle) {
    char err[256];
    if (pipeline(name, content, err, sizeof(err))) return 0;
    return needle == NULL || strstr(err, needle) != NULL;
}

static void test_typed_empty(void) {
    CHECK(accepted("e_int.suru",
        "vary xs as empty List of Int\n"
        "show xs\nshow invoke length using xs\n"), "empty Int list");
    CHECK(accepted("e_text.suru",
        "hold xs as empty List of Text\nshow xs\n"), "empty Text list");
    CHECK(accepted("e_bool.suru",
        "hold xs as empty List of Bool\nshow xs\n"), "empty Bool list");
    CHECK(accepted("e_map.suru",
        "vary m as empty Map of Text to Int\n"
        "show m\nshow invoke length using m\n"), "empty map");
    CHECK(accepted("e_assign.suru",
        "vary xs as empty List of Int\n"
        "set xs to list{1, 2}\nshow xs\n"), "empty then assign");
    CHECK(accepted("e_param.suru",
        "weave first taking xs as List of Int gives Int\n"
        "    give xs at 0\nfinish weave\n"
        "show invoke first using list{7}\n"), "empty type through params");
    CHECK(accepted("e_return.suru",
        "weave make gives List of Text\n"
        "    give empty List of Text\nfinish weave\n"
        "show invoke make using\n"), "empty returned");
    CHECK(rejected("e_lit.suru", "hold xs as list{}\n", "empty list"),
          "list{} still rejected");
    CHECK(rejected("e_maplit.suru", "hold m as map{}\n", "empty map"),
          "map{} still rejected");
    CHECK(accepted("v_nested_empty.suru",
        "vary xs as empty List of List of Int\n"
        "invoke append using xs, list{1}\nshow xs\n"), "nested empty valid");
}

static void test_list_mutation(void) {
    CHECK(accepted("m_ok.suru",
        "vary xs as list{1}\n"
        "invoke append using xs, 2\n"
        "invoke replace using xs, 0, 9\n"
        "invoke remove using xs, 1\n"
        "show xs\n"), "valid mutation sequence");
    CHECK(rejected("m_hold.suru",
        "hold xs as list{1}\ninvoke append using xs, 2\n", "immutable"),
          "append to hold rejected");
    CHECK(rejected("m_param.suru",
        "weave f taking xs as List of Int\n"
        "    invoke append using xs, 2\nfinish weave\n",
        "immutable"), "append to parameter rejected");
    CHECK(rejected("m_temp.suru",
        "invoke append using list{1}, 2\n", "mutable"),
          "append to temporary rejected");
    CHECK(rejected("m_type.suru",
        "vary xs as list{1}\ninvoke append using xs, text{a}\n",
        "expected Int"), "append wrong type rejected");
    CHECK(rejected("m_idx.suru",
        "vary xs as list{1}\ninvoke replace using xs, text{a}, 2\n",
        "must be Int"), "replace non-Int index rejected");
    CHECK(rejected("m_using.suru",
        "vary xs as list{1}\nhold ys as xs\ninvoke append using ys, 2\n",
        "immutable"), "append via hold alias rejected");
}

static void test_maps(void) {
    CHECK(accepted("mp_lit.suru",
        "hold ages as map{text{Amina} to 24, text{Brian} to 29}\n"
        "show ages\n"), "text->int map literal");
    CHECK(accepted("mp_intkey.suru",
        "hold m as map{1 to text{one}, 2 to text{two}}\n"
        "show invoke get using m, 2\n"), "int->text map literal");
    CHECK(accepted("mp_bool.suru",
        "hold m as map{true to 1, false to 0}\n"
        "show invoke contains using m, true\n"), "bool key map");
    CHECK(accepted("mp_ops.suru",
        "vary m as empty Map of Text to Bool\n"
        "invoke insert using m, text{a}, true\n"
        "invoke replace using m, text{a}, false\n"
        "invoke remove using m, text{a}\n"
        "show invoke contains using m, text{a}\n"), "map mutation sequence");
    CHECK(accepted("mp_type.suru",
        "hold m as map{1 to 2}\nshow invoke length using m\n"),
          "map length");
    CHECK(rejected("mp_mixedkey.suru",
        "hold m as map{1 to 2, text{a} to 3}\n", "same type"),
          "mixed key types rejected");
    CHECK(rejected("mp_mixedval.suru",
        "hold m as map{1 to 2, 2 to text{a}}\n", "same type"),
          "mixed value types rejected");
    CHECK(rejected("mp_gettype.suru",
        "hold m as map{1 to 2}\nshow invoke get using m, text{a}\n",
        "expected Int"), "get wrong key type rejected");
    CHECK(rejected("mp_contains.suru",
        "hold m as map{1 to 2}\nshow invoke contains using m, text{a}\n",
        "expected Int"), "contains wrong key type rejected");
    CHECK(rejected("mp_hold.suru",
        "hold m as map{1 to 2}\ninvoke insert using m, 3, 4\n",
        "immutable"), "insert into hold rejected");
    CHECK(rejected("mp_iter.suru",
        "hold m as map{1 to 2}\nrepeat each x in m\n    show x\nfinish repeat\n",
        "indexing requires a list"), "map iteration pending M6");
    CHECK(rejected("mp_eq.suru",
        "hold a as map{1 to 2}\nhold b as map{1 to 2}\nshow a is b\n",
        "equality on collections"), "map equality pending M4");
    CHECK(accepted("mp_nested.suru",
        "hold m as empty Map of Text to List of Int\n"), "nested map value valid");
}

static void test_ir_ops_present(void) {
    /* Lower a map+mutation program and confirm the 0.4 opcodes appear. */
    const char *path = write_fixture("ir_ops.suru",
        "vary xs as list{1}\n"
        "invoke append using xs, 2\n"
        "vary m as empty Map of Text to Int\n"
        "invoke insert using m, text{a}, 1\n"
        "show invoke contains using m, text{a}\n");
    Parser *p = parser_open(path);
    CHECK(p != NULL, "ir_ops parses");
    if (!p) return;
    AstNode *prog = parser_parse_program(p);
    parser_close(p);
    CHECK(prog != NULL, "ir_ops parse result");
    if (!prog) return;
    SemAnalyzer *sa = sem_new(path);
    CHECK(sem_analyze(sa, prog), "ir_ops semantic ok");
    sem_free(sa);
    IrModule *ir = ir_lower(prog);
    CHECK(ir != NULL, "ir_ops lowers");
    ast_free(prog);
    if (!ir) return;

    int seen_append = 0, seen_detach = 0, seen_release = 0;
    int seen_map_make = 0, seen_insert = 0, seen_contains = 0;
    for (int f = 0; f < ir->n_functions; f++) {
        for (int b = 0; b < ir->functions[f].n_blocks; b++) {
            for (int k = 0; k < ir->functions[f].blocks[b].n_instrs; k++) {
                IrOp op = ir->functions[f].blocks[b].instrs[k].op;
                if (op == IR_LIST_APPEND) seen_append = 1;
                if (op == IR_COLLECTION_DETACH) seen_detach = 1;
                if (op == IR_COLLECTION_RELEASE) seen_release = 1;
                if (op == IR_MAP_MAKE) seen_map_make = 1;
                if (op == IR_MAP_INSERT) seen_insert = 1;
                if (op == IR_MAP_CONTAINS) seen_contains = 1;
            }
        }
    }
    CHECK(seen_append, "IR contains list.append");
    CHECK(seen_detach, "IR contains collection.detach");
    CHECK(seen_release, "IR contains collection.release");
    CHECK(seen_map_make, "IR contains map.make");
    CHECK(seen_insert, "IR contains map.insert");
    CHECK(seen_contains, "IR contains map.contains");

    char *verr = NULL;
    CHECK(ir_verify(ir, &verr), "ir_ops verifies");
    free(verr);
    ir_free(ir);
}

int main(void) {
    make_tmpdir();
    test_typed_empty();
    test_list_mutation();
    test_maps();
    test_ir_ops_present();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}