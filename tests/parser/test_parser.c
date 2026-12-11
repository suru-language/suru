/*
 * test_parser.c - parser/AST tests for Milestone 3.
 * Valid inputs parse into the expected AST shapes; invalid inputs are
 * rejected with an error.
 */
#include "suru/parser.h"
#include "suru/ast.h"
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
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, msg); \
    } \
} while (0)

static char tmpdir[256];

static void make_tmpdir(void) {
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_parser_tests");
    mkdir("/tmp/kilo", 0755);
    mkdir(tmpdir, 0755);
}

static const char *fixture(const char *name, const char *content) {
    static char path[512];
    snprintf(path, sizeof(path), "%s/%s", tmpdir, name);
    FILE *f = fopen(path, "w");
    if (!f) { perror("fixture"); exit(1); }
    fputs(content, f);
    fclose(f);
    return path;
}

/* Parse content; returns program or NULL (error available via parser). */
static AstNode *parse_str(const char *name, const char *content,
                          const char **err_out, int *err_line, int *err_col) {
    const char *path = fixture(name, content);
    Parser *p = parser_open(path);
    if (!p) { if (err_out) *err_out = "parser_open failed"; return NULL; }
    AstNode *prog = parser_parse_program(p);
    if (!prog) {
        if (err_out) *err_out = parser_error(p);
        if (err_line) *err_line = parser_error_line(p);
        if (err_col) *err_col = parser_error_column(p);
    }
    parser_close(p);
    return prog;
}

static int count_fns(AstNode *prog) {
    return prog ? prog->n_functions : -1;
}

static void test_hello(void) {
    AstNode *p = parse_str("hello.suru",
        "craft main\n    show text{Hello, SURU!}\nfinish craft\n", NULL, NULL, NULL);
    CHECK(p != NULL, "hello parses");
    if (!p) return;
    CHECK_EQ:;
    CHECK_EQ_INT(count_fns(p), 1, "one function");
    AstNode *main_fn = p->functions[0];
    CHECK(main_fn->kind == AST_FUNC_DECL, "function kind");
    CHECK(strcmp(main_fn->name, "main") == 0, "function named main");
    CHECK_EQ_INT(main_fn->n_body, 1, "one statement in main");
    AstNode *show = main_fn->body[0];
    CHECK(show->kind == AST_SHOW, "first stmt is show");
    CHECK(show->expr->kind == AST_TEXT_LIT, "show expr is text literal");
    CHECK(strcmp(show->expr->text_value, "Hello, SURU!") == 0, "text value");
    ast_free(p);
}

static void test_precedence(void) {
    /* 1 plus 2 times 3  ==  1 plus (2 times 3) */
    AstNode *p = parse_str("prec.suru",
        "craft main\n    hold x as 1 plus 2 times 3\nfinish craft\n", NULL, NULL, NULL);
    CHECK(p != NULL, "precedence program parses");
    if (!p) return;
    AstNode *main_fn = p->functions[0];
    AstNode *decl = main_fn->body[0];
    CHECK(decl->kind == AST_VAR_DECL, "decl kind");
    CHECK_EQ_INT(decl->mutable, 0, "hold is immutable");
    CHECK(strcmp(decl->name, "x") == 0, "decl name x");
    AstNode *expr = decl->init;
    CHECK(expr->kind == AST_BINARY && expr->op == OP_PLUS, "top op is plus");
    CHECK(expr->rhs->kind == AST_BINARY && expr->rhs->op == OP_TIMES,
          "times binds tighter than plus");
    ast_free(p);
}

static void test_conditional(void) {
    AstNode *p = parse_str("cond.suru",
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
    AstNode *main_fn = p->functions[0];
    AstNode *choose = main_fn->body[1];
    CHECK(choose->kind == AST_CHOOSE, "choose kind");
    CHECK_EQ_INT(choose->n_arms, 2, "two arms (when + otherwise)");
    CHECK(choose->arms[0]->kind == AST_WHEN_ARM, "first arm is when");
    CHECK(choose->arms[0]->cond->kind == AST_BINARY &&
          choose->arms[0]->cond->op == OP_ABOVE, "cond is 'above'");
    CHECK(choose->arms[1]->kind == AST_OTHERWISE_ARM, "second arm is otherwise");
    ast_free(p);
}

static void test_assignment_and_vary(void) {
    AstNode *p = parse_str("vary.suru",
        "craft greet\n    show text{hi}\nfinish craft\n"
        "craft main\n"
        "    vary age as 25\n"
        "    set age to 26\n"
        "    invoke greet using\n"
        "finish craft\n", NULL, NULL, NULL);
    CHECK(p != NULL, "vary/assign/invoke parses");
    if (!p) return;
    CHECK_EQ_INT(count_fns(p), 2, "two functions");
    AstNode *main_fn = p->functions[1];
    CHECK_EQ_INT(main_fn->n_body, 3, "three statements in main");
    AstNode *decl = main_fn->body[0];
    CHECK(decl->kind == AST_VAR_DECL && decl->mutable == 1, "vary is mutable");
    AstNode *assign = main_fn->body[1];
    CHECK(assign->kind == AST_ASSIGN, "set is assignment");
    CHECK(strcmp(assign->target, "age") == 0, "assign target age");
    AstNode *invoke = main_fn->body[2];
    CHECK(invoke->kind == AST_INVOKE && strcmp(invoke->name, "greet") == 0,
          "invoke greet");
    ast_free(p);
}

static void test_invalid(void) {
    const char *err = NULL;
    int line = 0, col = 0;

    /* missing newline after show */
    AstNode *p = parse_str("inv1.suru",
        "craft main\n    show 1 show 2\nfinish craft\n", &err, &line, &col);
    CHECK(p == NULL, "two statements on one line rejected");
    CHECK(err && err[0], "error message for one-line");

    /* unterminated function (missing finish craft) */
    err = NULL;
    p = parse_str("inv2.suru",
        "craft main\n    show 1\n", &err, &line, &col);
    CHECK(p == NULL, "unterminated function rejected");

    /* missing 'as' in declaration */
    err = NULL;
    p = parse_str("inv3.suru",
        "craft main\n    hold x 5\nfinish craft\n", &err, &line, &col);
    CHECK(p == NULL, "missing 'as' rejected");

    /* expression missing operand */
    err = NULL;
    p = parse_str("inv4.suru",
        "craft main\n    hold x as 1 plus\nfinish craft\n", &err, &line, &col);
    CHECK(p == NULL, "dangling operator rejected");

    /* error position sanity */
    err = NULL; line = col = 0;
    p = parse_str("inv5.suru",
        "craft main\n    hold x 5\nfinish craft\n", &err, &line, &col);
    CHECK(p == NULL, "still rejected (position check)");
    CHECK_EQ_INT(line, 2, "error on line 2");
}

int main(void) {
    make_tmpdir();
    test_hello();
    test_precedence();
    test_conditional();
    test_assignment_and_vary();
    test_invalid();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
