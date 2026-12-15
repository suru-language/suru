#include "suru/parser.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

/*
 * Recursive-descent parser for SURU 0.2 (see docs/language/spec-0.2.md).
 *
 * program       ::= ( function_decl | top_statement )*
 * function_decl ::= "weave" ident param_clause? return_clause? NEWLINE
 *                   statement* "finish" "weave"
 * param_clause  ::= "taking" param ("," param)*
 * param         ::= ident "as" type_name
 * return_clause ::= "gives" type_name
 *
 * Statements are newline-terminated. Expression precedence per spec 0.2
 * section 5. Invocation arguments are greedy full expressions (decision D5).
 * Parenthesized expressions are primaries (decision D3).
 */

struct Parser {
    Lexer *lexer;
    const char *file;

    Token cur;    /* current token */
    Token peek;   /* one-token lookahead */

    int failed;
    char err[256];
    int err_line;
    int err_col;

    /* Argument-boundary state (0.3 nested-call rules):
     *  - call_depth counts nested invocation argument lists;
     *  - list_element_depth is nonzero while parsing a list literal element.
     * A comma inside a nested call (depth > 1) or inside a list element
     * (without parentheses) is rejected; entering (...) resets both. */
    int call_depth;
    int list_element_depth;
};

static void perr(Parser *p, const char *fmt, ...) {
    if (p->failed) return; /* keep the first error */
    va_list args;
    va_start(args, fmt);
    vsnprintf(p->err, sizeof(p->err), fmt, args);
    va_end(args);
    p->err_line = p->cur.line;
    p->err_col = p->cur.column;
    p->failed = 1;
}

static void advance(Parser *p) {
    Token old = p->cur;
    p->cur = p->peek;
    p->peek = lexer_next(p->lexer);
    token_free(&old);
}

/* If the current token is a lexer error, surface the lexer's message. */
static void check_lexer_error(Parser *p) {
    if (p->failed) return;
    if (p->cur.type == TOK_ERROR) {
        const char *msg = lexer_error(p->lexer);
        if (msg) {
            perr(p, "%s", msg);
        } else {
            perr(p, "lexical error");
        }
    }
}

Parser *parser_open(const char *file_name) {
    Lexer *l = lexer_open(file_name);
    if (!l) return NULL;
    Parser *p = (Parser *)calloc(1, sizeof(Parser));
    p->lexer = l;
    p->file = file_name;
    p->cur = lexer_next(l);
    p->peek = lexer_next(l);
    return p;
}

void parser_close(Parser *p) {
    if (!p) return;
    token_free(&p->cur);
    token_free(&p->peek);
    if (p->lexer) lexer_close(p->lexer);
    free(p);
}

const char *parser_error(const Parser *p) { return p->err; }
int parser_error_line(const Parser *p) { return p->err_line; }
int parser_error_column(const Parser *p) { return p->err_col; }

/* ------------------------------------------------------------------ */
/*  Token helpers                                                       */
/* ------------------------------------------------------------------ */
static int at(Parser *p, TokenType type) {
    return p->cur.type == type;
}

static int expect(Parser *p, TokenType type, const char *what) {
    if (at(p, type)) {
        advance(p);
        return 1;
    }
    perr(p, "expected %s, found '%s'", what, token_type_to_string(p->cur.type));
    return 0;
}

/*
 * Consume the second word of a multiword operator.
 * e.g. cur = TOK_DIVIDED, peek = TOK_BY  ->  OP_DIVIDED_BY
 * Returns OP_NONE (without consuming) if the pair does not match.
 */
static SuruOp multiword_at(Parser *p, TokenType first, TokenType second,
                           SuruOp combined) {
    if (p->cur.type == first && p->peek.type == second) {
        advance(p); /* consume first word; cur is now second */
        advance(p); /* consume second word */
        return combined;
    }
    return OP_NONE;
}

/* Capture an identifier string before consuming it. */
static char *take_ident(Parser *p, const char *what) {
    if (!at(p, TOK_IDENT)) {
        perr(p, "expected %s, found '%s'", what,
             token_type_to_string(p->cur.type));
        return NULL;
    }
    char *name = suru_strdup(p->cur.value.str_val);
    advance(p);
    return name;
}

/* Call names may be an identifier or a reserved collection builtin. */
static const char *builtin_name(TokenType t) {
    switch (t) {
        case TOK_LENGTH:   return "length";
        case TOK_APPEND:   return "append";
        case TOK_INSERT:   return "insert";
        case TOK_REMOVE:   return "remove";
        case TOK_REPLACE:  return "replace";
        case TOK_CONTAINS: return "contains";
        case TOK_GET:      return "get";
        case TOK_JOIN:     return "join";
        case TOK_TEXT_OF:  return "text_of";
        case TOK_ADD:      return "add";
        case TOK_DISCARD:  return "discard";
        case TOK_UNION:    return "union";
        case TOK_INTERSECTION: return "intersection";
        case TOK_DIFFERENCE: return "difference";
        case TOK_GATHER:     return "gather";
        case TOK_READ_TEXT:  return "read_text";
        case TOK_SORTED:     return "sorted";
        case TOK_SORTED_KEYS: return "sorted_keys";
        case TOK_AT:         return "at";
        default:           return NULL;
    }
}

static char *take_call_name(Parser *p) {
    const char *b = builtin_name(p->cur.type);
    if (b) {
        advance(p);
        return suru_strdup(b);
    }
    if (!at(p, TOK_IDENT)) {
        perr(p, "expected function name, found '%s'",
             token_type_to_string(p->cur.type));
        return NULL;
    }
    char *first = suru_strdup(p->cur.value.str_val);
    advance(p);
    /* Dotted reference: module.name (0.8). */
    if (at(p, TOK_DOT)) {
        advance(p);
        if (!at(p, TOK_IDENT)) {
            perr(p, "expected a name after '.' in a module reference");
            free(first);
            return NULL;
        }
        const char *second = p->cur.value.str_val;
        size_t n = strlen(first) + 1 + strlen(second) + 1;
        char *qualified = (char *)malloc(n);
        if (!qualified) { free(first); return NULL; }
        snprintf(qualified, n, "%s.%s", first, second);
        advance(p);
        free(first);
        return qualified;
    }
    return first;
}

/* ------------------------------------------------------------------ */
/*  Expression parsing (precedence per spec 0.2 section 5)              */
/* ------------------------------------------------------------------ */
static AstNode *parse_or(Parser *p);
static SuruType parse_type_name(Parser *p);

/* ---- primary ---- */
static AstNode *parse_invocation(Parser *p, int line, int col) {
    /* cur is TOK_INVOKE */
    advance(p);
    char *name = take_call_name(p);
    if (!name) return NULL;

    AstNode **args = NULL;
    int n_args = 0, cap = 0;
    int outer_list_depth = p->list_element_depth;

    if (at(p, TOK_USING)) {
        advance(p);
        p->call_depth++;
        /* Argument list: full expressions separated by commas. The list
         * ends at the first newline not preceded by a comma. A comma is
         * rejected when it belongs to an unparenthesized nested call or
         * to a call inside a bare list element (0.3 rules). */
        if (!at(p, TOK_NEWLINE) && !at(p, TOK_EOF)) {
            for (;;) {
                AstNode *arg = parse_or(p);
                if (!arg) { free(name); p->call_depth--; return NULL; }
                if (n_args + 1 > cap) {
                    cap = cap ? cap * 2 : 4;
                    args = (AstNode **)realloc(args, (size_t)cap * sizeof(AstNode *));
                }
                args[n_args++] = arg;
                if (at(p, TOK_COMMA)) {
                    if (p->call_depth > 1) {
                        perr(p, "nested invocation arguments must be parenthesized");
                        free(name);
                        p->call_depth--;
                        return NULL;
                    }
                    if (outer_list_depth > 0) {
                        perr(p, "parenthesize an invocation with arguments "
                                "when used as a list element");
                        free(name);
                        p->call_depth--;
                        return NULL;
                    }
                    advance(p);
                    /* After a comma, blank lines are allowed before the
                     * next argument. */
                    while (at(p, TOK_NEWLINE)) advance(p);
                    continue;
                }
                break;
            }
        }
        p->call_depth--;
    }
    return ast_call_new(name, args, n_args, line, col);
}

static AstNode *parse_primary(Parser *p) {
    int line = p->cur.line, col = p->cur.column;

    if (at(p, TOK_INT)) {
        long v = p->cur.value.int_val;
        advance(p);
        return ast_int_new(v, line, col);
    }
    if (at(p, TOK_TEXT)) {
        char *s = p->cur.value.str_val;
        p->cur.value.str_val = NULL; /* detach: parser takes ownership */
        advance(p); /* frees the now-string-less token, promotes peek */
        return ast_text_new(s, line, col);
    }
    if (at(p, TOK_TRUE)) {
        advance(p);
        return ast_bool_new(1, line, col);
    }
    if (at(p, TOK_FALSE)) {
        advance(p);
        return ast_bool_new(0, line, col);
    }
    if (at(p, TOK_IDENT)) {
        char *name = suru_strdup(p->cur.value.str_val);
        advance(p);
        /* Dotted reference: module.name (0.8). */
        if (at(p, TOK_DOT)) {
            advance(p);
            if (!at(p, TOK_IDENT)) {
                perr(p, "expected a name after '.' in a module reference");
                free(name);
                return NULL;
            }
            const char *second = p->cur.value.str_val;
            size_t n = strlen(name) + 1 + strlen(second) + 1;
            char *qualified = (char *)malloc(n);
            if (!qualified) { free(name); return NULL; }
            snprintf(qualified, n, "%s.%s", name, second);
            advance(p);
            free(name);
            name = qualified;
        }
        return ast_ident_new(name, line, col);
    }
    if (at(p, TOK_LPAREN)) {
        int saved_call = p->call_depth;
        int saved_list = p->list_element_depth;
        advance(p);
        /* Parentheses delimit nested argument commas. */
        p->call_depth = 0;
        p->list_element_depth = 0;
        AstNode *inner = parse_or(p);
        int closed = inner && expect(p, TOK_RPAREN, "')'");
        p->call_depth = saved_call;
        p->list_element_depth = saved_list;
        if (!closed) {
            ast_free(inner);
            return NULL;
        }
        return inner;
    }
    if (at(p, TOK_INVOKE)) {
        return parse_invocation(p, line, col);
    }
    if (at(p, TOK_LIST)) {
        advance(p);
        if (!expect(p, TOK_LBRACE, "'{' after 'list'")) return NULL;
        if (at(p, TOK_RBRACE)) {
            perr(p, "cannot infer element type of empty list literal");
            return NULL;
        }
        AstNode **elements = NULL;
        int n_elements = 0, cap = 0;
        for (;;) {
            int saved_list = p->list_element_depth;
            p->list_element_depth = 1;
            AstNode *elem = parse_or(p);
            p->list_element_depth = saved_list;
            if (!elem) goto list_fail;
            if (n_elements + 1 > cap) {
                cap = cap ? cap * 2 : 4;
                elements = (AstNode **)realloc(
                    elements, (size_t)cap * sizeof(AstNode *));
            }
            elements[n_elements++] = elem;
            if (at(p, TOK_COMMA)) {
                advance(p);
                continue;
            }
            break;
        }
        if (!expect(p, TOK_RBRACE, "'}' after list elements")) goto list_fail;
        return ast_list_new(elements, n_elements, line, col);

    list_fail:
        for (int i = 0; i < n_elements; i++) ast_free(elements[i]);
        free(elements);
        return NULL;
    }
    if (at(p, TOK_MAP)) {
        advance(p);
        if (!expect(p, TOK_LBRACE, "'{' after 'map'")) return NULL;
        if (at(p, TOK_RBRACE)) {
            perr(p, "cannot infer key/value type of empty map literal "
                    "(use 'empty Map of K to V')");
            return NULL;
        }
        AstNode **entries = NULL;
        int n_entries = 0, cap = 0;
        for (;;) {
            int eline = p->cur.line, ecol = p->cur.column;
            int saved_list = p->list_element_depth;
            p->list_element_depth = 1;
            AstNode *key = parse_or(p);
            p->list_element_depth = saved_list;
            if (!key) goto map_fail;
            if (!expect(p, TOK_TO, "'to' between map key and value")) {
                ast_free(key);
                goto map_fail;
            }
            p->list_element_depth = 1;
            AstNode *value = parse_or(p);
            p->list_element_depth = saved_list;
            if (!value) { ast_free(key); goto map_fail; }
            AstNode *entry = ast_map_entry_new(key, value, eline, ecol);
            if (n_entries + 1 > cap) {
                cap = cap ? cap * 2 : 4;
                entries = (AstNode **)realloc(
                    entries, (size_t)cap * sizeof(AstNode *));
            }
            entries[n_entries++] = entry;
            if (at(p, TOK_COMMA)) { advance(p); continue; }
            break;
        }
        if (!expect(p, TOK_RBRACE, "'}' after map entries")) goto map_fail;
        return ast_map_new(entries, n_entries, line, col);

    map_fail:
        for (int i = 0; i < n_entries; i++) ast_free(entries[i]);
        free(entries);
        return NULL;
    }
    if (at(p, TOK_SET) && p->peek.type == TOK_LBRACE) {
        advance(p); /* 'set' */
        advance(p); /* '{' */
        if (at(p, TOK_RBRACE)) {
            perr(p, "cannot infer element type of empty set literal "
                    "(use 'empty Set of T')");
            return NULL;
        }
        AstNode **elements = NULL;
        int n = 0, cap = 0;
        for (;;) {
            int saved_list = p->list_element_depth;
            p->list_element_depth = 1;
            AstNode *elem = parse_or(p);
            p->list_element_depth = saved_list;
            if (!elem) goto set_fail;
            if (n + 1 > cap) {
                cap = cap ? cap * 2 : 4;
                elements = (AstNode **)realloc(
                    elements, (size_t)cap * sizeof(AstNode *));
            }
            elements[n++] = elem;
            if (at(p, TOK_COMMA)) { advance(p); continue; }
            break;
        }
        if (!expect(p, TOK_RBRACE, "'}' after set elements")) goto set_fail;
        return ast_set_new(elements, n, line, col);
    set_fail:
        for (int i = 0; i < n; i++) ast_free(elements[i]);
        free(elements);
        return NULL;
    }
    if (at(p, TOK_EMPTY)) {
        advance(p);
        SuruType t = parse_type_name(p);
        if (t == TYPE_ERROR) return NULL;
        if (!suru_type_is_collection(t)) {
            perr(p, "'empty' requires a List or Map type, found %s",
                 suru_type_to_string(t));
            return NULL;
        }
        return ast_empty_collection_new(t, line, col);
    }
    perr(p, "expected expression, found '%s'",
         token_type_to_string(p->cur.type));
    return NULL;
}

/* ---- postfix indexing: xs at i (binds tighter than unary/binary) ---- */
static AstNode *parse_postfix(Parser *p) {
    AstNode *lhs = parse_primary(p);
    if (!lhs) return NULL;

    /* `at least` / `at most` are comparisons, not indexing. */
    while (at(p, TOK_AT) && p->peek.type != TOK_LEAST &&
           p->peek.type != TOK_MOST) {
        int line = p->cur.line, col = p->cur.column;
        advance(p); /* 'at' */
        AstNode *index = parse_primary(p);
        if (!index) { ast_free(lhs); return NULL; }
        lhs = ast_list_index_new(lhs, index, line, col);
    }
    return lhs;
}

/* ---- unary ---- */
static AstNode *parse_unary(Parser *p) {
    int line = p->cur.line, col = p->cur.column;
    if (at(p, TOK_NOT)) {
        advance(p);
        AstNode *operand = parse_unary(p);
        if (!operand) return NULL;
        return ast_unary_new(OP_NOT, operand, line, col);
    }
    if (at(p, TOK_MINUS)) {
        advance(p);
        AstNode *operand = parse_unary(p);
        if (!operand) return NULL;
        return ast_unary_new(OP_MINUS, operand, line, col);
    }
    return parse_postfix(p);
}

/* ---- multiplicative: times, divided by, remainder of ---- */
static AstNode *parse_multiplicative(Parser *p) {
    AstNode *lhs = parse_unary(p);
    if (!lhs) return NULL;
    for (;;) {
        SuruOp op = OP_NONE;
        int line = p->cur.line, col = p->cur.column;
        if (at(p, TOK_TIMES)) {
            advance(p);
            op = OP_TIMES;
        } else if ((op = multiword_at(p, TOK_DIVIDED, TOK_BY, OP_DIVIDED_BY))) {
            ;
        } else if ((op = multiword_at(p, TOK_REMAINDER, TOK_OF, OP_REMAINDER_OF))) {
            ;
        } else {
            break;
        }
        AstNode *rhs = parse_unary(p);
        if (!rhs) return NULL;
        lhs = ast_binary_new(op, lhs, rhs, line, col);
    }
    return lhs;
}

/* ---- additive: plus, minus ---- */
static AstNode *parse_additive(Parser *p) {
    AstNode *lhs = parse_multiplicative(p);
    if (!lhs) return NULL;
    while (at(p, TOK_PLUS) || at(p, TOK_MINUS)) {
        SuruOp op = at(p, TOK_PLUS) ? OP_PLUS : OP_MINUS;
        int line = p->cur.line, col = p->cur.column;
        advance(p);
        AstNode *rhs = parse_multiplicative(p);
        if (!rhs) return NULL;
        lhs = ast_binary_new(op, lhs, rhs, line, col);
    }
    return lhs;
}

/* ---- relational: above, below, at least, at most (non-assoc) ---- */
static AstNode *parse_relational(Parser *p) {
    AstNode *lhs = parse_additive(p);
    if (!lhs) return NULL;
    int line = p->cur.line, col = p->cur.column;
    SuruOp op = OP_NONE;
    if (at(p, TOK_ABOVE)) { advance(p); op = OP_ABOVE; }
    else if (at(p, TOK_BELOW)) { advance(p); op = OP_BELOW; }
    else if ((op = multiword_at(p, TOK_AT, TOK_LEAST, OP_AT_LEAST))) { ; }
    else if ((op = multiword_at(p, TOK_AT, TOK_MOST, OP_AT_MOST))) { ; }

    if (op != OP_NONE) {
        AstNode *rhs = parse_additive(p);
        if (!rhs) return NULL;
        return ast_binary_new(op, lhs, rhs, line, col);
    }
    return lhs;
}

/* ---- equality: is, differs from (non-assoc) ---- */
static AstNode *parse_equality(Parser *p) {
    AstNode *lhs = parse_relational(p);
    if (!lhs) return NULL;
    int line = p->cur.line, col = p->cur.column;
    SuruOp op = OP_NONE;
    if (at(p, TOK_IS)) { advance(p); op = OP_IS; }
    else if ((op = multiword_at(p, TOK_DIFFERS, TOK_FROM, OP_DIFFERS_FROM))) { ; }

    if (op != OP_NONE) {
        AstNode *rhs = parse_relational(p);
        if (!rhs) return NULL;
        return ast_binary_new(op, lhs, rhs, line, col);
    }
    return lhs;
}

/* ---- and / or ---- */
static AstNode *parse_and(Parser *p) {
    AstNode *lhs = parse_equality(p);
    if (!lhs) return NULL;
    while (at(p, TOK_AND)) {
        int line = p->cur.line, col = p->cur.column;
        advance(p);
        AstNode *rhs = parse_equality(p);
        if (!rhs) return NULL;
        lhs = ast_binary_new(OP_AND, lhs, rhs, line, col);
    }
    return lhs;
}

static AstNode *parse_or(Parser *p) {
    AstNode *lhs = parse_and(p);
    if (!lhs) return NULL;
    while (at(p, TOK_OR)) {
        int line = p->cur.line, col = p->cur.column;
        advance(p);
        AstNode *rhs = parse_and(p);
        if (!rhs) return NULL;
        lhs = ast_binary_new(OP_OR, lhs, rhs, line, col);
    }
    return lhs;
}

/* ------------------------------------------------------------------ */
/*  Statement parsing                                                   */
/* ------------------------------------------------------------------ */
static AstNode *parse_statement(Parser *p);

/* when/otherwise/repeat-nesting arm-like bodies: one or more statements */
static AstNode **parse_block_body(Parser *p, const char *context, int *out_n,
                                  int stop_at_repeat_end) {
    AstNode **body = NULL;
    int n = 0, cap = 0;
    while (!at(p, TOK_WHEN) && !at(p, TOK_OTHERWISE) &&
           !at(p, TOK_FINISH) && !at(p, TOK_EOF)) {
        if (at(p, TOK_NEWLINE)) { /* blank line */
            advance(p);
            continue;
        }
        AstNode *stmt = parse_statement(p);
        if (!stmt) goto fail;
        if (n + 1 > cap) {
            cap = cap ? cap * 2 : 8;
            body = (AstNode **)realloc(body, (size_t)cap * sizeof(AstNode *));
        }
        body[n++] = stmt;
        (void)context;
        (void)stop_at_repeat_end;
    }
    if (n == 0) {
        perr(p, "expected at least one statement in %s body", context);
        goto fail;
    }
    *out_n = n;
    return body;
fail:
    for (int i = 0; i < n; i++) ast_free(body[i]);
    free(body);
    return NULL;
}

static AstNode *parse_conditional(Parser *p) {
    int line = p->cur.line, col = p->cur.column;
    expect(p, TOK_CHOOSE, "'choose'");
    expect(p, TOK_NEWLINE, "newline after 'choose'");

    AstNode **arms = NULL;
    int n_arms = 0, cap = 0;

    while (at(p, TOK_WHEN)) {
        int wline = p->cur.line, wcol = p->cur.column;
        advance(p); /* 'when' */
        AstNode *cond = parse_or(p);
        if (!cond) goto fail;
        expect(p, TOK_NEWLINE, "newline after condition");

        int n_body = 0;
        AstNode **body = parse_block_body(p, "when", &n_body, 0);
        if (!body) { ast_free(cond); goto fail; }

        AstNode *arm = ast_when_new(cond, body, n_body, wline, wcol);
        if (n_arms + 1 > cap) {
            cap = cap ? cap * 2 : 4;
            arms = (AstNode **)realloc(arms, (size_t)cap * sizeof(AstNode *));
        }
        arms[n_arms++] = arm;
    }
    if (n_arms == 0) {
        perr(p, "'choose' requires at least one 'when' arm");
        goto fail;
    }

    if (at(p, TOK_OTHERWISE)) {
        int oline = p->cur.line, ocol = p->cur.column;
        advance(p);
        expect(p, TOK_NEWLINE, "newline after 'otherwise'");
        int n_body = 0;
        AstNode **body = parse_block_body(p, "otherwise", &n_body, 0);
        if (!body) goto fail;
        AstNode *arm = ast_otherwise_new(body, n_body, oline, ocol);
        if (n_arms + 1 > cap) {
            cap = cap ? cap * 2 : 4;
            arms = (AstNode **)realloc(arms, (size_t)cap * sizeof(AstNode *));
        }
        arms[n_arms++] = arm;
    }

    if (!expect(p, TOK_FINISH, "'finish'")) goto fail;
    if (!expect(p, TOK_CHOOSE, "'choose' after 'finish'")) goto fail;
    if (at(p, TOK_NEWLINE)) advance(p);

    return ast_choose_new(arms, n_arms, line, col);

fail:
    for (int i = 0; i < n_arms; i++) ast_free(arms[i]);
    free(arms);
    return NULL;
}

static AstNode *parse_loop(Parser *p) {
    int line = p->cur.line, col = p->cur.column;
    expect(p, TOK_REPEAT, "'repeat'");

    if (at(p, TOK_EACH)) {
        advance(p); /* 'each' */
        char *var = take_ident(p, "iteration variable name");
        if (!var) return NULL;
        if (!expect(p, TOK_IN, "'in' after iteration variable")) {
            free(var);
            return NULL;
        }
        AstNode *collection = parse_or(p);
        if (!collection) { free(var); return NULL; }
        if (!expect(p, TOK_NEWLINE, "newline after 'repeat each' header")) {
            free(var);
            ast_free(collection);
            return NULL;
        }

        int n_body = 0;
        AstNode **body = parse_block_body(p, "repeat each", &n_body, 0);
        if (!body) { free(var); ast_free(collection); return NULL; }

        if (!expect(p, TOK_FINISH, "'finish'")) {
            free(var); ast_free(collection); return NULL;
        }
        if (!expect(p, TOK_REPEAT, "'repeat' after 'finish'")) {
            free(var); ast_free(collection); return NULL;
        }
        if (at(p, TOK_NEWLINE)) advance(p);

        AstNode *node = ast_each_new(var, collection, body, n_body, line, col);
        free(var);
        return node;
    }

    if (!expect(p, TOK_WHILE, "'while' or 'each' after 'repeat'")) return NULL;

    AstNode *cond = parse_or(p);
    if (!cond) return NULL;
    expect(p, TOK_NEWLINE, "newline after loop condition");

    int n_body = 0;
    AstNode **body = parse_block_body(p, "repeat", &n_body, 0);
    if (!body) { ast_free(cond); return NULL; }

    if (!expect(p, TOK_FINISH, "'finish'")) {
        ast_free(cond);
        return NULL;
    }
    if (!expect(p, TOK_REPEAT, "'repeat' after 'finish'")) {
        ast_free(cond);
        return NULL;
    }
    if (at(p, TOK_NEWLINE)) advance(p);

    return ast_repeat_new(cond, body, n_body, line, col);
}

static SuruType parse_type_name(Parser *p) {
    if (at(p, TOK_INT_TYPE))  { advance(p); return TYPE_INT; }
    if (at(p, TOK_TEXT_TYPE)) { advance(p); return TYPE_TEXT; }
    if (at(p, TOK_BOOL_TYPE)) { advance(p); return TYPE_BOOL; }
    if (at(p, TOK_LIST_TYPE)) {
        advance(p);
        if (!expect(p, TOK_OF, "'of' after 'List'")) return TYPE_ERROR;
        SuruType elem = parse_type_name(p);
        if (elem == TYPE_ERROR) return TYPE_ERROR;
        return suru_type_list(elem);
    }
    if (at(p, TOK_SET_TYPE)) {
        advance(p);
        if (!expect(p, TOK_OF, "'of' after 'Set'")) return TYPE_ERROR;
        SuruType elem = parse_type_name(p);
        if (elem == TYPE_ERROR) return TYPE_ERROR;
        return suru_type_set(elem);
    }
    if (at(p, TOK_MAP_TYPE)) {
        advance(p);
        if (!expect(p, TOK_OF, "'of' after 'Map'")) return TYPE_ERROR;
        SuruType key = parse_type_name(p);
        if (key == TYPE_ERROR) return TYPE_ERROR;
        if (!expect(p, TOK_TO, "'to' between map key and value types"))
            return TYPE_ERROR;
        SuruType value = parse_type_name(p);
        if (value == TYPE_ERROR) return TYPE_ERROR;
        return suru_type_map(key, value);
    }
    perr(p, "expected a type name (Int, Text, Bool, List/Set of T, or "
            "Map of K to V), found '%s'", token_type_to_string(p->cur.type));
    return TYPE_ERROR;
}

static AstNode *parse_statement(Parser *p) {
    int line = p->cur.line, col = p->cur.column;

    if (at(p, TOK_HOLD) || at(p, TOK_VARY) || at(p, TOK_SHARE)) {
        int shared_ = at(p, TOK_SHARE);
        if (shared_) advance(p);
        int mutable_ = at(p, TOK_VARY);
        advance(p);
        char *name = take_ident(p, "variable name");
        if (!name) return NULL;
        if (!expect(p, TOK_AS, "'as'")) { free(name); return NULL; }
        AstNode *init = parse_or(p);
        if (!init) { free(name); return NULL; }
        if (!expect(p, TOK_NEWLINE, "newline after declaration")) {
            free(name);
            ast_free(init);
            return NULL;
        }
        AstNode *node = ast_var_new(name, mutable_, init, line, col);
        node->shared_ = shared_;
        return node;
    }

    if (at(p, TOK_SET)) {
        advance(p);
        char *name = take_ident(p, "variable name");
        if (!name) return NULL;
        if (!expect(p, TOK_TO, "'to'")) { free(name); return NULL; }
        AstNode *value = parse_or(p);
        if (!value) { free(name); return NULL; }
        if (!expect(p, TOK_NEWLINE, "newline after assignment")) {
            free(name);
            ast_free(value);
            return NULL;
        }
        return ast_assign_new(name, value, line, col);
    }

    if (at(p, TOK_SHOW)) {
        advance(p);
        AstNode *expr = parse_or(p);
        if (!expr) return NULL;
        if (!expect(p, TOK_NEWLINE, "newline after 'show' statement")) {
            ast_free(expr);
            return NULL;
        }
        return ast_show_new(expr, line, col);
    }

    if (at(p, TOK_GIVE)) {
        advance(p);
        if (at(p, TOK_NEWLINE)) { /* bare give */
            advance(p);
            return ast_give_new(NULL, line, col);
        }
        AstNode *expr = parse_or(p);
        if (!expr) return NULL;
        if (!expect(p, TOK_NEWLINE, "newline after 'give' statement")) {
            ast_free(expr);
            return NULL;
        }
        return ast_give_new(expr, line, col);
    }

    if (at(p, TOK_INVOKE)) {
        /* Statement-level invocation. Also parsed as a primary; here we
         * allow the trailing argument list to run to the newline. */
        AstNode *call = parse_invocation(p, line, col);
        if (!call) return NULL;
        if (!expect(p, TOK_NEWLINE, "newline after invocation")) {
            ast_free(call);
            return NULL;
        }
        /* convert AST_CALL_EXPR -> AST_INVOKE statement */
        AstNode *stmt = ast_invoke_new(call->name, call->args, call->n_args,
                                       line, col);
        /* transfer ownership of args/name; free the shell node only */
        free(call->name);
        call->name = NULL;
        call->args = NULL;
        call->n_args = 0;
        ast_free(call);
        return stmt;
    }

    if (at(p, TOK_CHOOSE)) {
        return parse_conditional(p);
    }

    if (at(p, TOK_REPEAT)) {
        return parse_loop(p);
    }

    if (at(p, TOK_LEAVE)) {
        advance(p);
        if (!expect(p, TOK_REPEAT, "'repeat' after 'leave'")) return NULL;
        if (!expect(p, TOK_NEWLINE, "newline after 'leave repeat'")) return NULL;
        return ast_leave_new(line, col);
    }

    if (at(p, TOK_SKIP)) {
        advance(p);
        if (!expect(p, TOK_REPEAT, "'repeat' after 'skip'")) return NULL;
        if (!expect(p, TOK_NEWLINE, "newline after 'skip repeat'")) return NULL;
        return ast_skip_new(line, col);
    }

    perr(p, "expected statement, found '%s'",
         token_type_to_string(p->cur.type));
    return NULL;
}

/* ------------------------------------------------------------------ */
/*  Function parsing                                                    */
/* ------------------------------------------------------------------ */
static AstNode *parse_function(Parser *p) {
    int line = p->cur.line, col = p->cur.column;
    int shared_ = 0;
    if (at(p, TOK_SHARE)) {
        shared_ = 1;
        advance(p);
    }
    expect(p, TOK_WEAVE, "'weave'");
    char *name = take_ident(p, "function name");
    if (!name) return NULL;

    AstNode *fn = ast_func_new(name, line, col);
    fn->shared_ = shared_;
    free(name);

    /* optional taking clause */
    if (at(p, TOK_TAKING)) {
        advance(p);
        for (;;) {
            char *pname = take_ident(p, "parameter name");
            if (!pname) goto fail;
            if (!expect(p, TOK_AS, "'as' in parameter")) { free(pname); goto fail; }
            SuruType ty = parse_type_name(p);
            if (ty == TYPE_ERROR) { free(pname); goto fail; }
            ast_add_param(fn, ast_param_new(pname, ty, line, col));
            free(pname);
            if (at(p, TOK_COMMA)) { advance(p); continue; }
            break;
        }
    }

    /* optional gives clause */
    if (at(p, TOK_GIVES)) {
        advance(p);
        SuruType rt = parse_type_name(p);
        if (rt == TYPE_ERROR) goto fail;
        fn->ret_type = rt;
    }

    if (!expect(p, TOK_NEWLINE, "newline after function header")) goto fail;

    while (!at(p, TOK_FINISH) && !at(p, TOK_EOF)) {
        if (at(p, TOK_NEWLINE)) {
            advance(p);
            continue;
        }
        AstNode *stmt = parse_statement(p);
        if (!stmt) goto fail;
        ast_add_body_stmt(fn, stmt);
    }

    if (!expect(p, TOK_FINISH, "'finish'")) goto fail;
    if (!expect(p, TOK_WEAVE, "'weave' after 'finish'")) goto fail;
    if (at(p, TOK_NEWLINE)) advance(p);
    return fn;

fail:
    ast_free(fn);
    return NULL;
}

/* ------------------------------------------------------------------ */
/*  Program parsing                                                     */
/* ------------------------------------------------------------------ */
AstNode *parser_parse_program(Parser *p) {
    AstNode *program = ast_program_new();
    int seen_code = 0;
    while (!at(p, TOK_EOF)) {
        check_lexer_error(p);
        if (p->failed) {
            ast_free(program);
            return NULL;
        }
        if (at(p, TOK_NEWLINE)) {
            advance(p);
            continue;
        }
        if (at(p, TOK_USE)) {
            int line = p->cur.line, col = p->cur.column;
            if (seen_code) {
                perr(p, "'use' declarations must appear before other statements");
                ast_free(program);
                return NULL;
            }
            advance(p);
            if (!at(p, TOK_IDENT)) {
                perr(p, "expected a module name after 'use'");
                ast_free(program);
                return NULL;
            }
            AstNode *use = ast_use_new(p->cur.value.str_val, line, col);
            advance(p);
            if (at(p, TOK_DOT)) {
                perr(p, "module names are single file stems in SURU 0.8");
                ast_free(use);
                ast_free(program);
                return NULL;
            }
            if (!expect(p, TOK_NEWLINE, "newline after 'use'")) {
                ast_free(use);
                ast_free(program);
                return NULL;
            }
            ast_add_use(program, use);
            continue;
        }
        if (at(p, TOK_WEAVE) || at(p, TOK_SHARE)) {
            if (at(p, TOK_SHARE) && p->peek.type == TOK_WEAVE) {
                AstNode *fn = parse_function(p);
                if (!fn) {
                    ast_free(program);
                    return NULL;
                }
                ast_add_function(program, fn);
                continue;
            }
            AstNode *stmt = parse_statement(p);
            if (!stmt) {
                ast_free(program);
                return NULL;
            }
            ast_add_top_stmt(program, stmt);
            seen_code = 1;
            continue;
        }
        AstNode *stmt = parse_statement(p);
        if (!stmt) {
            ast_free(program);
            return NULL;
        }
        ast_add_top_stmt(program, stmt);
        seen_code = 1;
    }
    return program;
}
