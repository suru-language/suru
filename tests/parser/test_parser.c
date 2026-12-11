/*
 * test_parser.c - Parser / AST assertion tests for Milestone 3.
 * Valid inputs parse to the expected AST shape; invalid inputs are rejected.
 */
#include "suru/parser.h"
#include "suru/ast.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int failures = 0;
static int checks = 0;

static void fail_eq(const char *file, int line, const char *msg,
                    long got, long expected) {
    failures++;
    fprintf(stderr, "FAIL %s:%d: %s (expected %ld, got %ld)\n",
            file, line, msg, expected, got);
}

#define CHECK(cond, msg) do { \
    checks++; \
    if (!(cond)) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

#define CHECK_EQ(got, expected, msg) do { \
    checks++; \
    if (!((got) == (expected))) { \
        fail_eq(__FILE__, __LINE__, (msg), (long)(got), (long)(expected)); \
    } \
} while (0)

static char tmpdir[256];

static void make_tmpdir(void) {
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_parser_tests");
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

static AstNode *parse_fixture(const char *name, const char *content,
                             const char **err_out, int *err_line, int *err_col) {
    const char *path = write_fixture(name, content);
    Parser *p = parser_open(path);
    if (!p) { if (err_out) *err_out = "open failed"; return NULL; }
    AstNode *prog = parser_parse_program(p);
    if (!prog) {
        if (err_out) *err_out = parser_error(p);
        if (err_line) *err_line = parser_error_line(p);
        if (err_col) *err_col = parser_error_column(p);
    }
    parser_close(p);
    return prog;
}

/* ------------------------------------------------------------------ */
static void test_hello(void) {
    AstNode *p = parse_fixture("hello.suru",
        "craft main\n"
        "    show text{Hello, SURU!}\n"
        "finish craft\n", NULL, NULL, NULL);
    CHECK(p != NULL, "hello parses");
    if (!p) return;
    CHECK(p->kind == AST_PROGRAM, "root is program");
    CHECK_EQ(p->n_functions, 1, "one function");
    AstNode *fn = p->functions[0];
    CHECK(fn->kind == AST_FUNC_DECL, "func decl kind");
    CHECK(strcmp(fn->name, "main") == 0, "func name 'main'");
    CHECK_EQ(fn->n_body, 1, "one body statement");
    AstNode *show = fn->body[0];
    CHECK(show->kind == AST_SHOW, "first stmt is show");
    CHECK(show->expr->kind == AST_TEXT_LIT, "show expr is text literal");
    CHECK(strcmp(show->expr->text_value, "Hello, SURU!") == 0, "text value");
    ast_free(p);
}

static void test_arithmetic(void) {
    AstNode *p = parse_fixture("arith.suru",
        "craft main\n"
        "    hold a as 10\n"
        "    vary b as 20\n"
        "    set b to b plus a\n"
        "    hold total as a times b\n"
        "    show total\n"
        "finish craft\n", NULL, NULL, NULL);
    CHECK(p != NULL, "arithmetic parses");
    if (!p) return;
    AstNode *fn = p->functions[0];
    CHECK_EQ(fn->n_body, 5, "five statements");
    /* hold immutable */
    AstNode *d = fn->body[0];
    CHECK(d->kind == AST_VAR_DECL && !d->mutable_, "hold is immutable");
    CHECK(strcmp(d->name, "a") == 0, "hold name");
    CHECK(d->init->kind == AST_INT_LIT && d->init->int_value == 10, "hold init 10");
    /* vary mutable */
    d = fn->body[1];
    CHECK(d->kind == AST_VAR_DECL && d->mutable_, "vary is mutable");
    /* set assignment */
    AstNode *a = fn->body[2];
    CHECK(a->kind == AST_ASSIGN && strcmp(a->target, "b") == 0, "assign target b");
    CHECK(a->expr->kind == AST_BINARY && a->expr->op == OP_PLUS, "assign expr plus");
    ast_free(p);
}

static void test_precedence(void) {
    /* 1 plus 2 times 3  ==  (1 plus (2 times 3)) */
    AstNode *p = parse_fixture("prec.suru",
        "craft main\n"
        "    hold x as 1 plus 2 times 3\n"
        "finish craft\n", NULL, NULL, NULL);
    CHECK(p != NULL, "precedence parses");
    if (!p) return;
    AstNode *expr = p->functions[0]->body[0]->init;
    CHECK(expr->kind == AST_BINARY && expr->op == OP_PLUS, "top op is plus");
    CHECK(expr->lhs->kind == AST_INT_LIT, "left is int 1");
    CHECK(expr->rhs->kind == AST_BINARY && expr->rhs->op == OP_TIMES, "right is times");
    CHECK(expr->rhs->lhs->kind == AST_INT_LIT && expr->rhs->lhs->int_value == 2, "2 * 3");
    ast_free(p);
}

static void test_conditionals(void) {
    AstNode *p = parse_fixture("cond.suru",
        "craft main\n"
        "    hold age as 25\n"
        "    choose\n"
        "        when age above 18\n"
        "            show text{Adult}\n"
        "        otherwise\n"
        "            show text{Minor}\n"
        "    finish choose\n"
        "finish craft\n", NULL, NULL, NULL);
    CHECK(p != NULL, "conditional parses");
    if (!p) return;
    AstNode *choose = p->functions[0]->body[1];
    CHECK(choose->kind == AST_CHOOSE, "choose kind");
    CHECK_EQ(choose->n_arms, 2, "two arms");
    CHECK(choose->arms[0]->kind == AST_WHEN_ARM, "arm[0] is when");
    CHECK(choose->arms[0]->cond->kind == AST_BINARY &&
          choose->arms[0]->cond->op == OP_ABOVE, "when condition is above");
    CHECK(choose->arms[1]->kind == AST_OTHERWISE_ARM, "arm[1] is otherwise");
    ast_free(p);
}

static void test_multiword_operators(void) {
    AstNode *p = parse_fixture("mwo.suru",
        "craft main\n"
        "    hold a as 10 divided by 3\n"
        "    hold b as 7 remainder of 2\n"
        "    hold c as a at least 5\n"
        "    hold d as a at most 9\n"
        "    hold e as a differs from 10\n"
        "    hold f as a is 5 and not a below 3\n"
        "finish craft\n", NULL, NULL, NULL);
    CHECK(p != NULL, "multiword operators parse");
    if (!p) return;
    CHECK(p->functions[0]->body[0]->init->op == OP_DIVIDED_BY, "divided by");
    CHECK(p->functions[0]->body[1]->init->op == OP_REMAINDER_OF, "remainder of");
    CHECK(p->functions[0]->body[2]->init->op == OP_AT_LEAST, "at least");
    CHECK(p->functions[0]->body[3]->init->op == OP_AT_MOST, "at most");
    CHECK(p->functions[0]->body[4]->init->op == OP_DIFFERS_FROM, "differs from");
    CHECK(p->functions[0]->body[5]->init->op == OP_AND, "and (precedence)");
    ast_free(p);
}

static void test_functions(void) {
    AstNode *p = parse_fixture("fns.suru",
        "craft greet\n"
        "    show text{Hello!}\n"
        "finish craft\n"
        "craft main\n"
        "    invoke greet using\n"
        "finish craft\n", NULL, NULL, NULL);
    CHECK(p != NULL, "functions/invoke parse");
    if (!p) return;
    CHECK_EQ(p->n_functions, 2, "two functions");
    AstNode *greet = p->functions[0];
    CHECK(strcmp(greet->name, "greet") == 0, "first fn is greet");
    CHECK(greet->body[0]->kind == AST_SHOW, "greet body");
    AstNode *main_fn = p->functions[1];
    CHECK(strcmp(main_fn->name, "main") == 0, "second fn is main");
    AstNode *call = main_fn->body[0];
    CHECK(call->kind == AST_INVOKE && strcmp(call->name, "greet") == 0, "invoke greet");
    ast_free(p);
}

static void test_invalid_inputs(void) {
    const char *err = NULL;
    int line = 0, col = 0;

    /* two statements on one line */
    err = NULL; line = col = 0;
    CHECK(parse_fixture("inv1.suru",
        "craft main\n    show 1 show 2\nfinish craft\n",
        &err, &line, &col) == NULL, "two stmts on one line rejected");
    CHECK(err != NULL, "error message present");

    /* missing finish craft */
    err = NULL;
    CHECK(parse_fixture("inv2.suru",
        "craft main\n    show 1\n",
        &err, NULL, NULL) == NULL, "unterminated function rejected");

    /* missing 'as' */
    err = NULL;
    CHECK(parse_fixture("inv3.suru",
        "craft main\n    hold x 5\nfinish craft\n",
        &err, NULL, NULL) == NULL, "missing 'as' rejected");

    /* dangling operator */
    err = NULL;
    CHECK(parse_fixture("inv4.suru",
        "craft main\n    hold x as 1 plus\nfinish craft\n",
        &err, NULL, NULL) == NULL, "dangling operator rejected");

    /* finish without craft */
    err = NULL;
    CHECK(parse_fixture("inv5.suru",
        "craft main\n    show 1\n    finish greet\n",
        &err, NULL, NULL) == NULL, "finish without 'craft' rejected");

    /* unterminated text literal */
    err = NULL;
    CHECK(parse_fixture("inv6.suru",
        "craft main\n    show text{oops\nfinish craft\n",
        &err, NULL, NULL) == NULL, "unterminated text rejected");

    /* error line/col reported */
    err = NULL; line = col = 0;
    parse_fixture("inv7.suru",
        "craft main\n    hold x 5\nfinish craft\n",
        &err, &line, &col);
    CHECK(line == 2 && col > 0, "error has line 2");
}

int main(void) {
    make_tmpdir();
    test_hello();
    test_arithmetic();
    test_precedence();
    test_conditionals();
    test_multiword_operators();
    test_functions();
    test_invalid_inputs();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}