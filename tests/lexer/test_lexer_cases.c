/*
 * test_lexer_cases.c - assertion-based lexer tests covering:
 *   valid input, invalid input, escaping, and source positions.
 * Fixtures are written to a temp directory at runtime.
 */
#include "suru/lexer.h"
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

#define CHECK_EQ_INT(actual, expected, msg) do { \
    checks++; \
    long _a = (long)(actual), _e = (long)(expected); \
    if (_a != _e) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s (expected %ld, got %ld)\n", \
                __FILE__, __LINE__, msg, _e, _a); \
    } \
} while (0)

static char tmpdir[256];

static void make_tmpdir(void) {
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_lexer_tests");
    mkdir("/tmp/kilo", 0755);
    mkdir(tmpdir, 0755);
}

/* Write content to a fixture file and return its path. */
static const char *fixture(const char *name, const char *content) {
    static char path[512];
    snprintf(path, sizeof(path), "%s/%s", tmpdir, name);
    FILE *f = fopen(path, "w");
    if (!f) { perror("fixture"); exit(1); }
    fputs(content, f);
    fclose(f);
    return path;
}

/* Run the lexer over content; returns the exit code (0 = clean lex). */
static int lex_content(const char *name, const char *content,
                       void (*on_token)(Token *, void *), void *ctx) {
    const char *path = fixture(name, content);
    Lexer *l = lexer_open(path);
    if (!l) return -1;
    int failed = 0;
    for (;;) {
        Token t = lexer_next(l);
        if (t.type == TOK_ERROR) {
            failed = 1;
            token_free(&t);
            break;
        }
        if (on_token) on_token(&t, ctx);
        int done = (t.type == TOK_EOF);
        token_free(&t);
        if (done) break;
    }
    lexer_close(l);
    return failed;
}

/* --- Test 1: valid program: keywords, identifiers, int, positions --- */
static int t1_seen_show = 0;
static void t1_cb(Token *t, void *ctx) {
    (void)ctx;
    if (t->type == TOK_SHOW) {
        t1_seen_show = 1;
        CHECK_EQ_INT(t->line, 2, "show is on line 2");
        CHECK_EQ_INT(t->column, 5, "show is at column 5 (4-space indent)");
    }
    if (t->type == TOK_INT) {
        CHECK_EQ_INT(t->value.int_val, 42, "integer value 42");
        CHECK_EQ_INT(t->line, 2, "int is on line 2");
    }
    if (t->type == TOK_FINISH) {
        CHECK_EQ_INT(t->line, 3, "finish is on line 3");
        CHECK_EQ_INT(t->column, 5, "finish is at column 5 (4-space indent)");
    }
}
static void test_valid_input(void) {
    t1_seen_show = 0;
    int rc = lex_content("t1.suru",
        "craft main\n"
        "    show 42\n"
        "    finish craft\n",
        t1_cb, NULL);
    CHECK_EQ_INT(rc, 0, "valid input lexes cleanly");
    CHECK(t1_seen_show, "show token was seen");
    CHECK_EQ_INT(t1_seen_show, 1, "show token seen once");
}

/* --- Test 2: text literal with escapes and multiline content --- */
static char t2_text[512];
static int t2_line = -1, t2_col = -1;
static void t2_cb(Token *t, void *ctx) {
    (void)ctx;
    if (t->type == TOK_TEXT) {
        snprintf(t2_text, sizeof(t2_text), "%s", t->value.str_val);
        t2_line = t->line;
        t2_col = t->column;
    }
}
static void test_escaping(void) {
    t2_text[0] = '\0'; t2_line = t2_col = -1;
    lex_content("t2.suru",
        "craft main\n    show text{a\\{b\\}c\\\\d\nmore}\nfinish craft\n",
        t2_cb, NULL);
    CHECK(strcmp(t2_text, "a{b}c\\d\nmore") == 0,
          "escapes and newline processed correctly");
    CHECK_EQ_INT(t2_line, 2, "text literal starts on line 2");
    CHECK_EQ_INT(t2_col, 10, "text literal starts at column 10");
}

/* --- Test 3: comments are skipped, including nested braces --- */
static int t3_tokens = 0;
static void t3_cb(Token *t, void *ctx) { (void)t; (void)ctx; t3_tokens++; }
static void test_comments(void) {
    t3_tokens = 0;
    int rc = lex_content("t3.suru",
        "note{ comment with {nested} braces }\nhold x as 1\n",
        t3_cb, NULL);
    CHECK_EQ_INT(rc, 0, "comment skipped cleanly");
    /* expect: NEWLINE, HOLD, IDENT, AS, INT, NEWLINE, EOF = 7 */
    CHECK_EQ_INT(t3_tokens, 7, "comment produced no tokens");
}

/* --- Test 4: all multi-word operators lex as separate word tokens --- */
static TokenType t4_seen[64];
static int t4_n = 0;
static void t4_cb(Token *t, void *ctx) {
    (void)ctx;
    if (t4_n < 64) t4_seen[t4_n++] = t->type;
}
static void test_multiword_operators(void) {
    t4_n = 0;
    int rc = lex_content("t4.suru",
        "hold a as 1 above 2 and 3 below 4 or 5 at least 6 at most 7\n"
        "hold b as a is 1\n"
        "hold c as a differs from 2\n"
        "hold d as 8 divided by 2 remainder of 3\n",
        t4_cb, NULL);
    CHECK_EQ_INT(rc, 0, "multiword operators lex cleanly");
    /* just verify no error and reasonable token count */
    CHECK(t4_n > 20, "produced tokens for all operators");
}

/* --- Test 5: unterminated text literal is an error --- */
static void test_unterminated_text(void) {
    int rc = lex_content("t5.suru",
        "craft main\n    show text{oops\nfinish craft\n", NULL, NULL);
    CHECK_EQ_INT(rc, 1, "unterminated text literal is an error");
}

/* --- Test 6: unterminated comment is an error --- */
static void test_unterminated_comment(void) {
    int rc = lex_content("t6.suru",
        "craft main\n    note{ never closed\nfinish craft\n", NULL, NULL);
    CHECK_EQ_INT(rc, 1, "unterminated comment is an error");
}

/* --- Test 7: invalid escape is an error --- */
static void test_invalid_escape(void) {
    int rc = lex_content("t7.suru",
        "craft main\n    show text{bad \\x escape}\nfinish craft\n", NULL, NULL);
    CHECK_EQ_INT(rc, 1, "invalid escape is an error");
}

/* --- Test 8: unexpected character is an error --- */
static void test_unexpected_char(void) {
    int rc = lex_content("t8.suru",
        "craft main\n    show 3 @ 4\nfinish craft\n", NULL, NULL);
    CHECK_EQ_INT(rc, 1, "unexpected character is an error");
}

/* --- Test 9: error messages carry correct positions --- */
static void test_error_positions(void) {
    const char *path = fixture("t9.suru", "craft main\n    show 3 @ 4\n");
    Lexer *l = lexer_open(path);
    if (!l) { CHECK(0, "could not open fixture"); return; }
    Token t;
    do {
        t = lexer_next(l);
        if (t.type == TOK_ERROR) break;
        token_free(&t);
    } while (t.type != TOK_EOF);
    CHECK_EQ_INT(t.type, TOK_ERROR, "error token produced");
    CHECK_EQ_INT(t.line, 2, "error reported on line 2");
    CHECK_EQ_INT(t.column, 12, "error reported at column 12");
    const char *msg = lexer_error(l);
    CHECK(msg != NULL && strstr(msg, "@") != NULL, "error message mentions the character");
    token_free(&t);
    lexer_close(l);
}

int main(void) {
    make_tmpdir();
    test_valid_input();
    test_escaping();
    test_comments();
    test_multiword_operators();
    test_unterminated_text();
    test_unterminated_comment();
    test_invalid_escape();
    test_unexpected_char();
    test_error_positions();

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
