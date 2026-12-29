#ifndef SURU_LEXER_H
#define SURU_LEXER_H

#include <stddef.h>
#include <stdio.h>

#include "suru/source.h"

typedef struct Lexer Lexer;

typedef enum {
    TOK_EOF,
    TOK_NEWLINE,
    TOK_IDENT,
    TOK_INT,
    TOK_TEXT,
    TOK_ERROR,
    TOK_LPAREN,   /* ( */
    TOK_RPAREN,   /* ) */
    TOK_COMMA,    /* , */
    TOK_LBRACE,   /* { (list literal) */
    TOK_RBRACE,   /* } (list literal) */

    /* 0.2/0.3 keywords */
    TOK_WEAVE,
    TOK_TAKING,
    TOK_GIVES,
    TOK_LEAVE,
    TOK_SKIP,
    TOK_WHILE,
    TOK_EACH,     /* repeat each */
    TOK_IN,       /* ... in collection */
    TOK_LIST,     /* list{...} literal */
    TOK_LIST_TYPE,/* List of T */
    TOK_MAP,      /* map{...} literal */
    TOK_MAP_TYPE, /* Map of K to V */
    TOK_SET_TYPE, /* Set of T */
    TOK_EMPTY,    /* empty List of T */

    /* Reserved collection builtins (0.4) */
    TOK_LENGTH,
    TOK_APPEND,
    TOK_INSERT,
    TOK_REMOVE,
    TOK_REPLACE,
    TOK_CONTAINS,
    TOK_GET,
    TOK_JOIN,
    TOK_TEXT_OF,
    TOK_ADD,
    TOK_DISCARD,

    /* Set algebra builtins (0.6) */
    TOK_UNION,
    TOK_INTERSECTION,
    TOK_DIFFERENCE,

    /* Text construction/access builtins (0.6) */
    TOK_GATHER,
    TOK_READ_TEXT,

    /* Sorted views (0.6) */
    TOK_SORTED,
    TOK_SORTED_KEYS,

    /* Process/IO builtins (0.9) */
    TOK_ARGUMENT_COUNT,
    TOK_ARGUMENT,
    TOK_FAIL_WITH,
    TOK_FILE_EXISTS,

    /* Text introspection builtin (0.11 backend support) */
    TOK_CHAR_CODE,

    /* Type names */
    TOK_INT_TYPE,     /* Int */
    TOK_TEXT_TYPE,    /* Text */
    TOK_BOOL_TYPE,    /* Bool */
    TOK_NOTHING,      /* Nothing */

    /* 0.1 keywords retained (TOK_CRAFT removed in 0.2) */
    TOK_HOLD,
    TOK_VARY,
    TOK_SET,
    TOK_INVOKE,
    TOK_CHOOSE,
    TOK_WHEN,
    TOK_OTHERWISE,
    TOK_FINISH,
    TOK_SHOW,
    TOK_GIVE,
    TOK_REPEAT,
    TOK_USING,
    TOK_TO,
    TOK_AS,

    TOK_PLUS,
    TOK_MINUS,
    TOK_TIMES,
    TOK_DIVIDED,   /* part of "divided by" */
    TOK_BY,
    TOK_REMAINDER, /* part of "remainder of" */
    TOK_OF,
    TOK_ABOVE,
    TOK_BELOW,
    TOK_AT,
    TOK_LEAST,
    TOK_MOST,
    TOK_IS,
    TOK_DIFFERS,   /* part of "differs from" */
    TOK_FROM,
    TOK_AND,
    TOK_OR,
    TOK_NOT,
    TOK_TRUE,
    TOK_FALSE,

    /* 0.8 module support */
    TOK_USE,
    TOK_SHARE,
    TOK_DOT
} TokenType;

typedef struct {
    TokenType type;
    int line;      /* 1-based */
    int column;    /* 1-based; retained for API compatibility */
    SourceSpan span; /* end-exclusive UTF-8 byte range */
    union {
        long int_val;
        char *str_val; /* heap-allocated; caller frees via token_free */
    } value;
} Token;

Lexer *lexer_open(const char *file_name);
void lexer_close(Lexer *l);
Token lexer_next(Lexer *l);
const char *lexer_error(const Lexer *l);
void token_free(Token *t);
const char *token_type_to_string(TokenType type);

#endif /* SURU_LEXER_H */
