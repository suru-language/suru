#include "suru/lexer.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include <stdarg.h>

/* ------------------------------------------------------------------ */
/*  Keyword table                                                       */
/* ------------------------------------------------------------------ */
typedef struct { const char *name; TokenType type; } Keyword;

static const Keyword KEYWORDS[] = {
    {"hold",       TOK_HOLD},
    {"vary",       TOK_VARY},
    {"set",        TOK_SET},
    {"weave",      TOK_WEAVE},
    {"taking",     TOK_TAKING},
    {"gives",      TOK_GIVES},
    {"nothing",    TOK_NOTHING},
    {"leave",      TOK_LEAVE},
    {"skip",       TOK_SKIP},
    {"while",      TOK_WHILE},
    {"Int",        TOK_INT_TYPE},
    {"Text",       TOK_TEXT_TYPE},
    {"Bool",       TOK_BOOL_TYPE},
    {"Nothing",    TOK_NOTHING},
    {"invoke",     TOK_INVOKE},
    {"choose",     TOK_CHOOSE},
    {"when",       TOK_WHEN},
    {"otherwise",  TOK_OTHERWISE},
    {"finish",     TOK_FINISH},
    {"show",       TOK_SHOW},
    {"give",       TOK_GIVE},
    {"repeat",     TOK_REPEAT},
    {"using",      TOK_USING},
    {"to",         TOK_TO},
    {"as",         TOK_AS},
    {"plus",       TOK_PLUS},
    {"minus",      TOK_MINUS},
    {"times",      TOK_TIMES},
    {"divided",    TOK_DIVIDED},
    {"by",         TOK_BY},
    {"remainder",  TOK_REMAINDER},
    {"of",         TOK_OF},
    {"above",      TOK_ABOVE},
    {"below",      TOK_BELOW},
    {"at",         TOK_AT},
    {"least",      TOK_LEAST},
    {"most",       TOK_MOST},
    {"is",         TOK_IS},
    {"differs",    TOK_DIFFERS},
    {"from",       TOK_FROM},
    {"and",        TOK_AND},
    {"or",         TOK_OR},
    {"not",        TOK_NOT},
    {"true",       TOK_TRUE},
    {"false",      TOK_FALSE},
    {"each",       TOK_EACH},
    {"in",         TOK_IN},
    {"list",       TOK_LIST},
    {"List",       TOK_LIST_TYPE},
    {"length",     TOK_LENGTH},
    {"map",        TOK_MAP},
    {"Map",        TOK_MAP_TYPE},
    {"empty",      TOK_EMPTY},
    {"Set",        TOK_SET_TYPE},
    {"join",       TOK_JOIN},
    {"text_of",    TOK_TEXT_OF},
    {"add",        TOK_ADD},
    {"discard",    TOK_DISCARD},
    {"union",      TOK_UNION},
    {"intersection", TOK_INTERSECTION},
    {"difference", TOK_DIFFERENCE},
    {"gather",     TOK_GATHER},
    {"read_text",  TOK_READ_TEXT},
    {"sorted",     TOK_SORTED},
    {"sorted_keys", TOK_SORTED_KEYS},
    {"argument_count", TOK_ARGUMENT_COUNT},
    {"argument",   TOK_ARGUMENT},
    {"fail_with",  TOK_FAIL_WITH},
    {"file_exists", TOK_FILE_EXISTS},
    {"char_code",   TOK_CHAR_CODE},
    {"append",     TOK_APPEND},
    {"insert",     TOK_INSERT},
    {"remove",     TOK_REMOVE},
    {"replace",    TOK_REPLACE},
    {"contains",   TOK_CONTAINS},
    {"get",        TOK_GET},
    {"use",        TOK_USE},
    {"share",      TOK_SHARE},
    {NULL,         0}
};

static TokenType keyword_type(const char *word) {
    for (const Keyword *k = KEYWORDS; k->name; k++) {
        if (strcmp(word, k->name) == 0) return k->type;
    }
    return TOK_IDENT;
}

/* ------------------------------------------------------------------ */
/*  Lexer state                                                         */
/* ------------------------------------------------------------------ */
struct Lexer {
    const char *file;
    FILE *fp;
    int line;     /* 1-based; line of next character */
    int column;   /* 1-based; column of next character */
    int next;     /* next character to process, or EOF */
    char err[256];
};

static int peek(Lexer *l)  { return l->next; }

static int advance(Lexer *l) {
    int c = l->next;
    if (c == '\n') {
        l->line++;
        l->column = 1;
    } else if (c != EOF) {
        l->column++;
    }
    l->next = fgetc(l->fp);
    return c;
}

Lexer *lexer_open(const char *file_name) {
    FILE *fp = fopen(file_name, "r");
    if (!fp) return NULL;
    Lexer *l = (Lexer *)malloc(sizeof(Lexer));
    l->file = file_name;
    l->fp   = fp;
    l->line = 1;
    l->column = 1;
    l->next = fgetc(fp);
    l->err[0] = '\0';
    return l;
}

void lexer_close(Lexer *l) {
    if (l) {
        if (l->fp) fclose(l->fp);
        free(l);
    }
}

const char *lexer_error(const Lexer *l) {
    return l->err[0] ? l->err : NULL;
}

static void set_error(Lexer *l, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(l->err, sizeof(l->err), fmt, args);
    va_end(args);
}

/* ------------------------------------------------------------------ */
/*  Token construction helpers                                          */
/* ------------------------------------------------------------------ */
static Token make(TokenType type, int line, int col) {
    Token t;
    t.type = type;
    t.line = line;
    t.column = col;
    t.value.int_val = 0;
    return t;
}

static Token make_int(long v, int line, int col) {
    Token t = make(TOK_INT, line, col);
    t.value.int_val = v;
    return t;
}

static Token make_str(TokenType type, char *s, int line, int col) {
    Token t = make(type, line, col);
    t.value.str_val = s;
    return t;
}


/* Attach a trustworthy end-exclusive range after the token has been read.
 * The lexer consumes input byte-by-byte, so columns are UTF-8 byte columns. */
static Token with_span(Lexer *l, Token t, int start_line, int start_col) {
    t.span.source_id = 0; /* Assigned by the parser/source registry in a later phase. */
    t.span.start.line = (uint32_t)start_line;
    t.span.start.column = (uint32_t)start_col;
    t.span.end.line = (uint32_t)l->line;
    t.span.end.column = (uint32_t)l->column;
    t.span.known = 1;
    return t;
}

/* ------------------------------------------------------------------ */
/*  Low-level helpers                                                  */
/* ------------------------------------------------------------------ */
static void skip_space(Lexer *l) {
    while (peek(l) == ' ' || peek(l) == '\t')
        advance(l);
}

static int is_ident_start(int c) {
    return isalpha(c) || c == '_';
}

static int is_ident_char(int c) {
    return isalnum(c) || c == '_';
}

/* Read identifier into a heap-allocated buffer (caller frees). */
static char *read_ident(Lexer *l) {
    size_t cap = 32;
    size_t len = 0;
    char *buf = (char *)malloc(cap);
    while (is_ident_char(peek(l))) {
        if (len + 1 >= cap) { cap *= 2; buf = (char *)realloc(buf, cap); }
        buf[len++] = (char)advance(l);
    }
    buf[len] = '\0';
    return buf;
}

/* Read integer value. */
static long read_int(Lexer *l) {
    long v = 0;
    while (isdigit(peek(l))) {
        v = v * 10 + (advance(l) - '0');
    }
    return v;
}

/*
 * Read braced content (comment or text literal).
 * The opening brace has already been consumed.
 * is_text: 1 for text literal, 0 for comment.
 * On success: returns heap-allocated string for text, NULL for comment.
 * On error: sets *err to 1 and returns NULL.
 */
static char *read_brace_content(Lexer *l, int is_text, int *err) {
    size_t cap = 128;
    size_t len = 0;
    char *buf = is_text ? (char *)malloc(cap) : NULL;
    int depth = 1;

    *err = 0; /* success unless overwritten below */

    while (depth > 0) {
        int c = peek(l);
        if (c == EOF) {
            *err = 1;
            set_error(l, "unterminated %s", is_text ? "text" : "comment");
            free(buf);
            return NULL;
        }
        c = advance(l);

        int literal = 0;
        if (is_text && c == '\\') {
            int n = peek(l);
            if (n == '{' || n == '}' || n == '\\') {
                c = advance(l);
                literal = 1;
            } else {
                *err = 1;
                set_error(l, "invalid escape");
                free(buf);
                return NULL;
            }
        }

        if (!literal && c == '{') {
            depth++;
        } else if (!literal && c == '}') {
            depth--;
            if (depth == 0) break; /* not part of content */
        }

        if (is_text) {
            if (len + 1 >= cap) { cap *= 2; buf = (char *)realloc(buf, cap); }
            buf[len++] = (char)c;
        }
    }

    if (is_text) {
        buf[len] = '\0';
        return buf;
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/*  Public API                                                         */
/* ------------------------------------------------------------------ */
Token lexer_next(Lexer *l) {
    for (;;) {
        /* Skip horizontal whitespace */
        skip_space(l);

        int line = l->line;
        int col  = l->column;
        int c = peek(l);

        /* EOF */
        if (c == EOF) {
            return with_span(l, make(TOK_EOF, line, col), line, col);
        }

        /* Newline */
        if (c == '\n') {
            advance(l);
            return with_span(l, make(TOK_NEWLINE, line, col), line, col);
        }

        /* Identifier or keyword */
        if (is_ident_start(c)) {
            char *word = read_ident(l);

            /* 0.2 removed 'craft' (functions use 'weave'). */
            if (strcmp(word, "craft") == 0 && peek(l) != '{') {
                free(word);
                set_error(l,
                    "unknown word 'craft' (functions are declared with 'weave' in SURU 0.2)");
                return with_span(l, make(TOK_ERROR, line, col), line, col);
            }

            /* Check for 'note{' comment start */
            if (strcmp(word, "note") == 0 && peek(l) == '{') {
                free(word);
                advance(l); /* consume '{' */
                int err;
                read_brace_content(l, 0, &err);
                if (err) return with_span(l, make(TOK_ERROR, line, col), line, col);
                continue; /* skip comment, get next token */
            }

            /* Check for 'text{' literal start */
            if (strcmp(word, "text") == 0 && peek(l) == '{') {
                free(word);
                advance(l); /* consume '{' */
                int err;
                char *content = read_brace_content(l, 1, &err);
                if (err) return with_span(l, make(TOK_ERROR, line, col), line, col);
                return with_span(l, make_str(TOK_TEXT, content, line, col), line, col);
            }

            TokenType kt = keyword_type(word);
            if (kt != TOK_IDENT) {
                free(word);
                return with_span(l, make(kt, line, col), line, col);
            }
            return with_span(l, make_str(TOK_IDENT, word, line, col), line, col);
        }

        /* Integer literal */
        if (isdigit(c)) {
            long v = read_int(l);
            return with_span(l, make_int(v, line, col), line, col);
        }

        /* Punctuation (0.2/0.3) */
        if (c == '(') { advance(l); return with_span(l, make(TOK_LPAREN, line, col), line, col); }
        if (c == ')') { advance(l); return with_span(l, make(TOK_RPAREN, line, col), line, col); }
        if (c == ',') { advance(l); return with_span(l, make(TOK_COMMA, line, col), line, col); }
        if (c == '{') { advance(l); return with_span(l, make(TOK_LBRACE, line, col), line, col); }
        if (c == '}') { advance(l); return with_span(l, make(TOK_RBRACE, line, col), line, col); }
        if (c == '.') { advance(l); return with_span(l, make(TOK_DOT, line, col), line, col); }

        /* Unknown character */
        advance(l);
        set_error(l, "unexpected character '%c' (ASCII %d)", c, c);
        return with_span(l, make(TOK_ERROR, line, col), line, col);
    }
}

const char *token_type_to_string(TokenType type) {
    switch (type) {
#define X(t) case t: return #t;
        X(TOK_EOF)
        X(TOK_NEWLINE)
        X(TOK_IDENT)
        X(TOK_INT)
        X(TOK_TEXT)
        X(TOK_ERROR)
        X(TOK_LPAREN)
        X(TOK_RPAREN)
        X(TOK_COMMA)
        X(TOK_LBRACE)
        X(TOK_RBRACE)
        X(TOK_WEAVE)
        X(TOK_TAKING)
        X(TOK_GIVES)
        X(TOK_LEAVE)
        X(TOK_SKIP)
        X(TOK_WHILE)
        X(TOK_EACH)
        X(TOK_IN)
        X(TOK_LIST)
        X(TOK_LIST_TYPE)
        X(TOK_LENGTH)
        X(TOK_MAP)
        X(TOK_MAP_TYPE)
        X(TOK_EMPTY)
        X(TOK_SET_TYPE)
        X(TOK_JOIN)
        X(TOK_TEXT_OF)
        X(TOK_ADD)
        X(TOK_DISCARD)
        X(TOK_UNION)
        X(TOK_INTERSECTION)
        X(TOK_DIFFERENCE)
        X(TOK_GATHER)
        X(TOK_READ_TEXT)
        X(TOK_SORTED)
        X(TOK_SORTED_KEYS)
        X(TOK_ARGUMENT_COUNT)
        X(TOK_ARGUMENT)
        X(TOK_FAIL_WITH)
        X(TOK_FILE_EXISTS)
        X(TOK_APPEND)
        X(TOK_INSERT)
        X(TOK_REMOVE)
        X(TOK_REPLACE)
        X(TOK_CONTAINS)
        X(TOK_GET)
        X(TOK_USE)
        X(TOK_SHARE)
        X(TOK_DOT)
        X(TOK_INT_TYPE)
        X(TOK_TEXT_TYPE)
        X(TOK_BOOL_TYPE)
        X(TOK_NOTHING)
        X(TOK_HOLD)
        X(TOK_VARY)
        X(TOK_SET)
        X(TOK_INVOKE)
        X(TOK_CHOOSE)
        X(TOK_WHEN)
        X(TOK_OTHERWISE)
        X(TOK_FINISH)
        X(TOK_SHOW)
        X(TOK_GIVE)
        X(TOK_REPEAT)
        X(TOK_USING)
        X(TOK_TO)
        X(TOK_AS)
        X(TOK_PLUS)
        X(TOK_MINUS)
        X(TOK_TIMES)
        X(TOK_DIVIDED)
        X(TOK_BY)
        X(TOK_REMAINDER)
        X(TOK_OF)
        X(TOK_ABOVE)
        X(TOK_BELOW)
        X(TOK_AT)
        X(TOK_LEAST)
        X(TOK_MOST)
        X(TOK_IS)
        X(TOK_DIFFERS)
        X(TOK_FROM)
        X(TOK_AND)
        X(TOK_OR)
        X(TOK_NOT)
        X(TOK_TRUE)
        X(TOK_FALSE)
#undef X
        default: return "<unknown>";
    }
}

void token_free(Token *t) {
    if ((t->type == TOK_IDENT || t->type == TOK_TEXT) && t->value.str_val) {
        free(t->value.str_val);
        t->value.str_val = NULL;
    }
}