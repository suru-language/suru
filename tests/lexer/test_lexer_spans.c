/* Focused source-span regression tests. */
#include "suru/lexer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL: %s\n", (m)); return 1; } } while (0)
#define EQ(a, b, m) CHECK((a) == (b), (m))

int main(void) {
    const char *path = "/tmp/suru_lexer_spans.suru";
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL, "create fixture");
    fputs("show 42\n", f);
    fclose(f);

    Lexer *l = lexer_open(path);
    CHECK(l != NULL, "open fixture");
    Token t = lexer_next(l);
    EQ(t.type, TOK_SHOW, "show token");
    CHECK(t.span.known, "show span known");
    EQ(t.span.start.line, 1, "show start line");
    EQ(t.span.start.column, 1, "show start column");
    EQ(t.span.end.line, 1, "show end line");
    EQ(t.span.end.column, 5, "show end exclusive column");
    token_free(&t);

    t = lexer_next(l);
    EQ(t.type, TOK_INT, "integer token");
    EQ(t.span.start.column, 6, "integer start column");
    EQ(t.span.end.column, 8, "integer end exclusive column");
    token_free(&t);

    t = lexer_next(l);
    EQ(t.type, TOK_NEWLINE, "newline token");
    EQ(t.span.start.line, 1, "newline start line");
    EQ(t.span.start.column, 8, "newline start column");
    EQ(t.span.end.line, 2, "newline end line");
    EQ(t.span.end.column, 1, "newline end column");
    token_free(&t);

    t = lexer_next(l);
    EQ(t.type, TOK_EOF, "EOF token");
    EQ(t.span.start.line, 2, "EOF line");
    EQ(t.span.start.column, t.span.end.column, "EOF empty range");
    token_free(&t);
    lexer_close(l);
    remove(path);

    /* UTF-8 columns count bytes: the two-byte character advances by 2. */
    path = "/tmp/suru_lexer_spans_utf8.suru";
    f = fopen(path, "wb");
    CHECK(f != NULL, "create UTF-8 fixture");
    fputs("show text{é}\\n", f);
    fclose(f);
    l = lexer_open(path);
    CHECK(l != NULL, "open UTF-8 fixture");
    t = lexer_next(l);
    EQ(t.type, TOK_SHOW, "UTF-8 fixture show token");
    token_free(&t);
    t = lexer_next(l);
    EQ(t.type, TOK_TEXT, "UTF-8 text token");
    EQ(t.span.start.column, 6, "UTF-8 text starts at byte column 6");
    EQ(t.span.end.column, 14, "UTF-8 text ends at byte column 14");
    token_free(&t);
    lexer_close(l);
    remove(path);

    puts("source span tests passed");
    return 0;
}
