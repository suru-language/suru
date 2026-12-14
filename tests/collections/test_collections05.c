/*
 * test_collections05.c - SURU 0.5 features: sets, nested collections,
 * collection iteration, structural equality, and dynamic Text.
 */
#include "suru/parser.h"
#include "suru/semantic.h"
#include "suru/ir.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int failures = 0, checks = 0;
#define CHECK(c, m) do { checks++; if (!(c)) { failures++; \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, m); } } while (0)

static char tmpdir[256];
static void make_tmpdir(void) {
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_c05_tests");
    mkdir("/tmp/kilo", 0755); mkdir(tmpdir, 0755);
}
static const char *fx(const char *n, const char *c) {
    static char p[512];
    snprintf(p, sizeof(p), "%s/%s", tmpdir, n);
    FILE *f = fopen(p, "w"); if (!f) { perror("fx"); exit(1); }
    fputs(c, f); fclose(f); return p;
}
static int pipeline(const char *n, const char *c, char *err, size_t cap) {
    const char *p = fx(n, c);
    if (err && cap) err[0] = 0;
    Parser *pp = parser_open(p);
    if (!pp) return 0;
    AstNode *prog = parser_parse_program(pp);
    if (!prog) { if (err && cap) snprintf(err, cap, "%s", parser_error(pp));
                 parser_close(pp); return 0; }
    parser_close(pp);
    SemAnalyzer *sa = sem_new(p);
    int ok = sem_analyze(sa, prog);
    if (!ok && err && cap && sem_error_count(sa) > 0)
        snprintf(err, cap, "%s", sem_error(sa, 0));
    sem_free(sa);
    if (!ok) { ast_free(prog); return 0; }
    IrModule *ir = ir_lower(prog);
    ast_free(prog);
    if (!ir) { if (err && cap) snprintf(err, cap, "lower failed"); return 0; }
    char *verr = NULL;
    if (!ir_verify(ir, &verr)) {
        if (err && cap) snprintf(err, cap, "%s", verr ? verr : "verify failed");
        free(verr); ir_free(ir); return 0;
    }
    free(verr); ir_free(ir); return 1;
}
static int ok(const char *n, const char *c) {
    char e[256]; int r = pipeline(n, c, e, sizeof(e));
    if (!r) fprintf(stderr, "  (rejected: %s)\n", e);
    return r;
}
static int bad(const char *n, const char *c, const char *needle) {
    char e[256]; if (pipeline(n, c, e, sizeof(e))) return 0;
    return needle == NULL || strstr(e, needle) != NULL;
}

static void test_sets(void) {
    CHECK(ok("s1", "vary s as empty Set of Int\ninvoke add using s, 1\n"
                   "invoke add using s, 1\nshow s\nshow invoke length using s\n"),
          "set add/collapse/length");
    CHECK(ok("s2", "vary s as set{text{a}, text{b}}\n"
                   "invoke discard using s, text{a}\nshow s\n"), "set discard");
    CHECK(ok("s3", "hold s as set{1, 2}\nshow invoke contains using s, 2\n"),
          "set contains");
    CHECK(ok("s4", "hold a as set{1, 2}\nhold b as set{2, 1}\nshow a is b\n"),
          "set equality unordered");
    CHECK(ok("s5", "hold s as set{list{1}, list{1}}\nshow s\n"),
          "set of collections collapses duplicates");
    CHECK(bad("s6", "hold s as set{1, text{a}}\n", "same type"), "mixed set");
    CHECK(bad("s7", "hold s as set{1}\ninvoke add using s, 2\n", "immutable"),
          "add to hold rejected");
    CHECK(bad("s8", "vary s as empty Set of Int\ninvoke add using s, text{a}\n",
              "expected Int"), "set element type");
    CHECK(bad("s9", "hold m as set{1}\nshow invoke get using m, 1\n",
              "requires a Map"), "set get rejected");
}

static void test_nested(void) {
    CHECK(ok("n1", "hold xs as list{list{1, 2}, list{3}}\nshow xs\n"
                   "show xs at 0 at 1\n"), "nested list literal/at");
    CHECK(ok("n2", "hold m as map{text{k} to list{9}}\n"
                   "show invoke get using m, text{k}\n"), "map of list");
    CHECK(ok("n3", "hold xs as list{1, 2}\nhold ys as list{1, 2}\n"
                   "show xs is ys\n"), "list equality ordered");
    CHECK(ok("n4", "hold xs as list{1, 2}\nhold ys as list{2, 1}\n"
                   "show xs is ys\n"), "list equality order-sensitive");
    CHECK(ok("n5", "hold m as map{1 to 2, 3 to 4}\n"
                   "hold n as map{3 to 4, 1 to 2}\nshow m is n\n"),
          "map equality unordered");
    CHECK(ok("n6", "hold xs as list{map{text{a} to set{1}}}\nshow xs\n"),
          "deep nesting");
    CHECK(bad("n7", "hold xs as list{1, text{a}}\n", "same type"), "mixed nested");
}

static void test_iteration(void) {
    CHECK(ok("i1", "hold m as map{text{a} to 1}\n"
                   "repeat each k in m\n    show k\nfinish repeat\n"),
          "map key iteration");
    CHECK(ok("i2", "hold s as set{1, 2}\n"
                   "repeat each e in s\n    show e\nfinish repeat\n"),
          "set iteration");
    CHECK(ok("i3", "hold xs as list{list{1}, list{2}}\n"
                   "repeat each inner in xs\n"
                   "    repeat each e in inner\n        show e\n"
                   "    finish repeat\nfinish repeat\n"), "nested iteration");
    CHECK(bad("i4", "repeat each c in text{ab}\n    show c\nfinish repeat\n",
              "requires a List, Map, or Set"), "text not iterable");
}

static void test_text(void) {
    CHECK(ok("t1", "show invoke join using text{a}, text{b}, text{c}\n"),
          "join 3 args");
    CHECK(ok("t2", "hold n as 7\nshow invoke text_of using n\n"), "text_of int");
    CHECK(ok("t3", "show invoke text_of using true\n"), "text_of bool");
    CHECK(ok("t4", "show invoke length using text{caf\u00e9}\n"), "text length");
    CHECK(ok("t5", "hold a as text{x}\nhold b as text{x}\nshow a is b\n"),
          "text content equality");
    CHECK(ok("t6",
        "vary m as empty Map of Text to Int\n"
        "hold k as invoke join using text{a}, text{b}\n"
        "invoke insert using m, k, 1\n"
        "show m\n"), "dynamic map key");
    CHECK(bad("t7", "show invoke join using text{a}\n", "2 or more"),
          "join arity");
    CHECK(bad("t8", "show invoke join using text{a}, 1\n", "Text"),
          "join non-text");
    CHECK(bad("t9", "show invoke text_of using list{1}\n", "Int, Bool, or Text"),
          "text_of collection rejected");
}

int main(void) {
    make_tmpdir();
    test_sets();
    test_nested();
    test_iteration();
    test_text();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
