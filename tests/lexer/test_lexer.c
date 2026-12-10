#include "suru/lexer.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: test_lexer <file.suru>\n");
        return 1;
    }

    Lexer *l = lexer_open(argv[1]);
    if (!l) {
        perror("lexer_open");
        return 1;
    }

    Token t;
    do {
        t = lexer_next(l);
        printf("%d:%d %s", t.line, t.column, token_type_to_string(t.type));
        if (t.type == TOK_INT) {
            printf(" %ld", t.value.int_val);
        } else if (t.type == TOK_IDENT || t.type == TOK_TEXT) {
            printf(" '%s'", t.value.str_val);
        }
        printf("\n");
        token_free(&t);
    } while (t.type != TOK_EOF && t.type != TOK_ERROR);

    lexer_close(l);
    return t.type == TOK_ERROR ? 1 : 0;
}
