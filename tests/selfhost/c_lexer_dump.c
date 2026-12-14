#include "suru/lexer.h"
#include <stdio.h>
#include <string.h>

static void escape_text(const char *s) {
    if (!s) return;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        switch (*p) {
            case '\n': fputs("\\n", stdout); break;
            case '\r': fputs("\\r", stdout); break;
            case '\t': fputs("\\t", stdout); break;
            case '\\': fputs("\\\\", stdout); break;
            case '{':  fputs("\\{", stdout); break;
            case '}':  fputs("\\}", stdout); break;
            default:   fputc(*p, stdout); break;
        }
    }
}

static const char *error_class(const char *msg) {
    if (!msg) return "lexical";
    if (strstr(msg, "unterminated text")) return "unterminated_text";
    if (strstr(msg, "unterminated comment")) return "unterminated_comment";
    if (strstr(msg, "invalid escape")) return "invalid_escape";
    if (strstr(msg, "unknown word")) return "unknown_word";
    if (strstr(msg, "unexpected character")) return "unexpected_char";
    return "lexical";
}

static void dump_file(const char *path) {
    printf("FILE %s\n", path);
    Lexer *l = lexer_open(path);
    if (!l) {
        printf("ERROR open 0 0\n");
        return;
    }
    for (;;) {
        Token t = lexer_next(l);
        if (t.type == TOK_ERROR) {
            printf("ERROR %s %d %d\n", error_class(lexer_error(l)),
                   t.line, t.column);
            token_free(&t);
            break;
        }
        printf("TOKEN %s %d %d", token_type_to_string(t.type), t.line, t.column);
        if (t.type == TOK_INT) {
            printf(" %ld", t.value.int_val);
        } else if (t.type == TOK_IDENT || t.type == TOK_TEXT) {
            putchar(' ');
            escape_text(t.value.str_val);
        }
        putchar('\n');
        int eof = t.type == TOK_EOF;
        token_free(&t);
        if (eof) break;
    }
    lexer_close(l);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <file.suru>...\n", argv[0]);
        return 2;
    }
    for (int i = 1; i < argc; i++) dump_file(argv[i]);
    return 0;
}
