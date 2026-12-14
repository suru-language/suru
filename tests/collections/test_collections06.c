/*
 * test_collections06.c - SURU 0.6 features: set algebra, text construction
 * and access, and sorted collection views.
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
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_c06_tests");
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

static void test_set_algebra(void) {
    CHECK(ok("sa1", "hold a as set{1, 2, 3}\nhold b as set{3, 4}\n"
                     "show invoke union using a, b\n"
                     "show invoke intersection using a, b\n"
                     "show invoke difference using a, b\n"),
          "set algebra on Int sets");
    CHECK(ok("sa2", "hold a as set{text{x}, text{y}}\n"
                     "hold b as set{text{y}, text{z}}\n"
                     "show invoke union using a, b\n"), "Text set union");
    CHECK(ok("sa3", "hold a as set{true}\nhold b as set{false}\n"
                     "show invoke intersection using a, b\n"), "Bool set algebra");
    CHECK(ok("sa4", "hold a as empty Set of Int\n"
                     "hold b as set{1}\n"
                     "show invoke union using a, b\n"
                     "show invoke difference using b, a\n"),
          "typed empty operands");
    CHECK(ok("sa5", "hold a as set{list{1}}\nhold b as set{list{1}, list{2}}\n"
                     "show invoke union using a, b\n"), "nested set elements");
    CHECK(ok("sa6", "hold a as set{1}\nhold b as set{2}\n"
                     "hold c as invoke union using a, b\n"
                     "hold d as invoke union using a, b\n"
                     "show c is d\n"), "repeated algebra is deterministic");
    CHECK(ok("sa7", "hold a as set{1, 2}\nhold b as set{2, 3}\n"
                     "show invoke union using a, b\nshow a\nshow b\n"),
          "operands unchanged (hold accepted)");
    CHECK(bad("sa8", "hold a as set{1}\nhold b as set{text{x}}\n"
                     "show invoke union using a, b\n", "operand type"),
          "mismatched element types rejected");
    CHECK(bad("sa9", "hold a as list{1}\nhold b as set{1}\n"
                     "show invoke union using a, b\n", "requires two Set"),
          "non-set operand rejected");
    CHECK(bad("sa10", "hold a as set{1}\nshow invoke union using a\n",
               "expects 2"), "algebra arity rejected");
}

static void test_text_construction(void) {
    CHECK(ok("tx1", "hold t as text{café}\nshow invoke at using t, 0\n"
                     "show invoke at using t, 3\n"), "text at code point");
    CHECK(ok("tx2", "vary parts as empty List of Text\n"
                     "invoke append using parts, text{a}\n"
                     "invoke append using parts, invoke text_of using 1\n"
                     "show invoke gather using parts\n"), "gather list of text");
    CHECK(ok("tx3", "show invoke gather using empty List of Text\n"),
          "gather empty list");
    CHECK(ok("tx4", "show invoke read_text using text{examples/hello.suru}\n"),
          "read_text path");
    CHECK(bad("tx5", "show invoke at using list{1}, 0\n", "requires a Text"),
          "at on list rejected");
    CHECK(bad("tx6", "show invoke at using text{a}, text{0}\n", "must be Int"),
          "text index type rejected");
    CHECK(bad("tx7", "show invoke gather using list{1}\n", "List of Text"),
          "gather requires Text elements");
    CHECK(bad("tx8", "show invoke read_text using 1\n", "Text path"),
          "read_text requires Text");
    CHECK(bad("tx9", "show invoke read_text using text{a}, text{b}\n", "expects 1"),
          "read_text arity");
}

static void test_sorted_views(void) {
    CHECK(ok("sv1", "hold s as set{3, 1, 2}\nshow invoke sorted using s\n"),
          "sorted Int set");
    CHECK(ok("sv2", "hold s as set{text{b}, text{a}}\n"
                     "show invoke sorted using s\n"), "sorted Text set");
    CHECK(ok("sv3", "hold s as set{true, false}\n"
                     "show invoke sorted using s\n"), "sorted Bool set");
    CHECK(ok("sv4", "hold m as map{text{b} to 2, text{a} to 1}\n"
                     "show invoke sorted_keys using m\n"), "sorted map keys");
    CHECK(ok("sv5", "hold s as empty Set of Int\n"
                     "show invoke sorted using s\n"), "sorted empty set");
    CHECK(bad("sv6", "hold xs as list{1}\nshow invoke sorted using xs\n",
               "requires a Set"), "sorted on list rejected");
    CHECK(bad("sv7", "hold s as set{1}\nshow invoke sorted_keys using s\n",
               "requires a Map"), "sorted_keys on set rejected");
    CHECK(bad("sv8", "hold s as set{list{1}}\nshow invoke sorted using s\n",
               "requires Int, Bool, or Text"), "sorted nested elements rejected");
    CHECK(bad("sv9", "hold m as map{list{1} to 2}\n"
                     "show invoke sorted_keys using m\n",
               "requires Int, Bool, or Text"), "sorted nested keys rejected");
    CHECK(bad("sv10", "hold s as set{1}\nshow invoke sorted using\n",
                "expects 1"), "sorted arity");
}

int main(void) {
    make_tmpdir();
    test_set_algebra();
    test_text_construction();
    test_sorted_views();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
