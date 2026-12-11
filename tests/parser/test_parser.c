/*
 * test_parser.c - Parser / AST assertion tests for SURU 0.1 -> 0.2.
 * Valid inputs parse to the expected AST shape; invalid inputs rejected.
 * 0.2: `weave` declarations, top-level statements, calls in expressions,
 * typed parameters, returns, parens, loops.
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

static int rejected(const char *name, const char *content) {
    return parse_fixture(name, content, NULL, NULL, NULL) == NULL;
}

/* ------------------------------------------------------------------ */
static void test_hello(void) {
    AstNode *p = parse_fixture("hello.suru",
        "show text{Hello, SURU!}\n", NULL, NULL, NULL);
    CHECK(p != NULL, "hello parses");
    if (!p) return;
    CHECK(p->kind == AST_PROGRAM, "root is program");
    CHECK_EQ(p->n_functions, 0, "no functions");
    CHECK_EQ(p->n_body, 1, "one top-level statement");
    AstNode *show = p->body[0];
    CHECK(show->kind == AST_SHOW, "first stmt is show");
    CHECK(show->expr->kind == AST_TEXT_LIT, "show expr is text literal");
    CHECK(strcmp(show->expr->text_value, "Hello, SURU!") == 0, "text value");
    ast_free(p);
}

static void test_arithmetic(void) {
    AstNode *p = parse_fixture("arith.suru",
        "hold a as 10\n"
        "vary b as 20\n"
        "set b to b plus a\n"
        "hold total as a times b\n"
        "show total\n", NULL, NULL, NULL);
    CHECK(p != NULL, "arithmetic parses");
    if (!p) return;
    CHECK_EQ(p->n_body, 5, "five top-level statements");
    AstNode *d = p->body[0];
    CHECK(d->kind == AST_VAR_DECL && !d->mutable_, "hold is immutable");
    CHECK(strcmp(d->name, "a") == 0, "hold name");
    CHECK(d->init->kind == AST_INT_LIT && d->init->int_value == 10, "hold init 10");
    d = p->body[1];
    CHECK(d->kind == AST_VAR_DECL && d->mutable_, "vary is mutable");
    AstNode *a = p->body[2];
    CHECK(a->kind == AST_ASSIGN && strcmp(a->target, "b") == 0, "assign target b");
    CHECK(a->expr->kind == AST_BINARY && a->expr->op == OP_PLUS, "assign expr plus");
    ast_free(p);
}

static void test_precedence(void) {
    AstNode *p = parse_fixture("prec.suru",
        "hold x as 1 plus 2 times 3\n", NULL, NULL, NULL);
    CHECK(p != NULL, "precedence parses");
    if (!p) return;
    AstNode *expr = p->body[0]->init;
    CHECK(expr->kind == AST_BINARY && expr->op == OP_PLUS, "top op is plus");
    CHECK(expr->lhs->kind == AST_INT_LIT, "left is int 1");
    CHECK(expr->rhs->kind == AST_BINARY && expr->rhs->op == OP_TIMES, "right is times");
    CHECK(expr->rhs->lhs->kind == AST_INT_LIT && expr->rhs->lhs->int_value == 2, "2 * 3");
    ast_free(p);
}

static void test_function_signature(void) {
    AstNode *p = parse_fixture("sig.suru",
        "weave add taking left as Int, right as Int gives Int\n"
        "    give left plus right\n"
        "finish weave\n"
        "hold total as invoke add using 1, 2\n"
        "show total\n", NULL, NULL, NULL);
    CHECK(p != NULL, "signature parses");
    if (!p) return;
    CHECK_EQ(p->n_functions, 1, "one function");
    AstNode *fn = p->functions[0];
    CHECK(fn->kind == AST_FUNC_DECL, "func kind");
    CHECK(strcmp(fn->name, "add") == 0, "func name add");
    CHECK_EQ(fn->n_params, 2, "two params");
    CHECK(strcmp(fn->params[0]->name, "left") == 0 &&
          fn->params[0]->param_type == TYPE_INT, "param 0");
    CHECK(strcmp(fn->params[1]->name, "right") == 0 &&
          fn->params[1]->param_type == TYPE_INT, "param 1");
    CHECK(fn->ret_type == TYPE_INT, "returns Int");
    /* top-level: hold + show */
    CHECK_EQ(p->n_body, 2, "two top-level statements");
    AstNode *expr = p->body[0]->init;
    CHECK(expr->kind == AST_CALL_EXPR, "init is a call expression");
    CHECK(strcmp(expr->name, "add") == 0, "callee add");
    CHECK_EQ(expr->n_args, 2, "two arguments");
    ast_free(p);
}

static void test_zero_param_and_nothing_return(void) {
    AstNode *p = parse_fixture("zg.suru",
        "weave greet\n"
        "    show text{hi}\n"
        "finish weave\n"
        "invoke greet using\n", NULL, NULL, NULL);
    CHECK(p != NULL, "zero-arg parses");
    if (!p) return;
    AstNode *fn = p->functions[0];
    CHECK_EQ(fn->n_params, 0, "zero params");
    CHECK(fn->ret_type == TYPE_NOTHING, "returns Nothing");
    CHECK(p->body[0]->kind == AST_INVOKE, "statement invocation");
    ast_free(p);
}

static void test_conditionals(void) {
    AstNode *p = parse_fixture("cond.suru",
        "hold age as 25\n"
        "choose\n"
        "    when age above 18\n"
        "        show text{Adult}\n"
        "    otherwise\n"
        "        show text{Minor}\n"
        "finish choose\n", NULL, NULL, NULL);
    CHECK(p != NULL, "conditional parses");
    if (!p) return;
    AstNode *choose = p->body[1];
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
        "hold a as 10 divided by 3\n"
        "hold b as 7 remainder of 2\n"
        "hold c as a at least 5\n"
        "hold d as a at most 9\n"
        "hold e as a differs from 10\n"
        "hold f as a is 5 and not a below 3\n", NULL, NULL, NULL);
    CHECK(p != NULL, "multiword operators parse");
    if (!p) return;
    CHECK(p->body[0]->init->op == OP_DIVIDED_BY, "divided by");
    CHECK(p->body[1]->init->op == OP_REMAINDER_OF, "remainder of");
    CHECK(p->body[2]->init->op == OP_AT_LEAST, "at least");
    CHECK(p->body[3]->init->op == OP_AT_MOST, "at most");
    CHECK(p->body[4]->init->op == OP_DIFFERS_FROM, "differs from");
    CHECK(p->body[5]->init->op == OP_AND, "and (precedence)");
    ast_free(p);
}

static void test_parens(void) {
    AstNode *p = parse_fixture("parens.suru",
        "hold x as (1 plus 2) times 3\n", NULL, NULL, NULL);
    CHECK(p != NULL, "parens parse");
    if (!p) return;
    AstNode *expr = p->body[0]->init;
    CHECK(expr->kind == AST_BINARY && expr->op == OP_TIMES, "top is times");
    CHECK(expr->lhs->kind == AST_BINARY && expr->lhs->op == OP_PLUS, "left is plus");
    ast_free(p);
}

static void test_loops_parse(void) {
    AstNode *p = parse_fixture("loops.suru",
        "vary n as 0\n"
        "repeat while n below 5\n"
        "    choose\n"
        "        when n is 2\n"
        "            skip repeat\n"
        "        otherwise\n"
        "            leave repeat\n"
        "    finish choose\n"
        "    set n to n plus 1\n"
        "finish repeat\n", NULL, NULL, NULL);
    CHECK(p != NULL, "loops parse");
    if (!p) return;
    AstNode *loop = p->body[1];
    CHECK(loop->kind == AST_REPEAT, "repeat kind");
    CHECK(loop->body[0]->kind == AST_CHOOSE, "choose inside loop");
    AstNode *choose = loop->body[0];
    CHECK(choose->arms[0]->body[0]->kind == AST_SKIP, "skip repeat node");
    CHECK(choose->arms[1]->body[0]->kind == AST_LEAVE, "leave repeat node");
    ast_free(p);
}

static void test_invalid_inputs(void) {
    const char *err = NULL;
    int line = 0;

    CHECK(rejected("inv1.suru",
        "show 1 show 2\n"), "two stmts on one line rejected");

    CHECK(rejected("inv2.suru",
        "weave f\n    show 1\n"), "unterminated function rejected");

    err = NULL; line = 0;
    CHECK(parse_fixture("inv3.suru",
        "hold x 5\n", &err, &line, NULL) == NULL, "missing 'as' rejected");
    CHECK_EQ(line, 1, "missing-as error line 1");

    CHECK(rejected("inv4.suru",
        "hold x as 1 plus\n"), "dangling operator rejected");

    CHECK(rejected("inv5.suru",
        "weave f\n    show 1\n    finish greet\n"),
          "finish without 'weave' rejected");

    CHECK(rejected("inv6.suru",
        "show text{oops\n"), "unterminated text rejected");

    CHECK(rejected("inv7.suru",
        "craft main\n    show 1\nfinish craft\n"), "craft rejected in 0.2");
}

int main(void) {
    make_tmpdir();
    test_hello();
    test_arithmetic();
    test_precedence();
    test_function_signature();
    test_zero_param_and_nothing_return();
    test_conditionals();
    test_multiword_operators();
    test_parens();
    test_loops_parse();
    test_invalid_inputs();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
