#include "suru/parser.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

/*
 * Recursive-descent parser for SURU 0.1 (see docs/language/spec-0.1.md).
 *
 * Statement grammar (newline-terminated, per spec):
 *   program      ::= function*
 *   function     ::= "craft" ident NEWLINE statement* "finish" "craft" NEWLINE?
 *   declaration  ::= ("hold"|"vary") ident "as" expression NEWLINE
 *   assignment   ::= "set" ident "to" expression NEWLINE
 *   show         ::= "show" expression NEWLINE
 *   invoke       ::= "invoke" ident "using" NEWLINE
 *   conditional  ::= "choose" NEWLINE when+ otherwise? "finish" "choose" NEWLINE?
 *   when         ::= "when" expression NEWLINE statement+
 *   otherwise    ::= "otherwise" NEWLINE statement+
 *
 * Expression precedence (lowest to highest), matching the spec:
 *   or < and < equality < relational < additive < multiplicative < unary < primary
 * Multiword operators are combined from two tokens:
 *   DIVIDED+BY, REMAINDER+OF, AT+LEAST, AT+MOST, DIFFERS+FROM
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
    token_free(&p->cur);
    p->cur = p->peek;
    p->peek = lexer_next(p->lexer);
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

static int accept(Parser *p, TokenType type) {
    if (at(p, type)) {
        advance(p);
        return 1;
    }
    return 0;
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

/* ------------------------------------------------------------------ */
/*  Expression parsing (precedence per spec section 3.4)                */
/* ------------------------------------------------------------------ */
static AstNode *parse_or(Parser *p);
static AstNode *parse_primary(Parser *p);

/* ---- primary ---- */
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
        char *name = suru_strdup(p->cur.value.str_val); /* capture before consuming */
        advance(p);
        return ast_ident_new(name, line, col);
    }
    perr(p, "expected expression, found '%s'",
         token_type_to_string(p->cur.type));
    return NULL;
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
    return parse_primary(p);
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

/* ---- and ---- */
static AstNode *parse_and_real(Parser *p) {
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

/* ---- or ---- */
static AstNode *parse_or(Parser *p) {
    AstNode *lhs = parse_and_real(p);
    if (!lhs) return NULL;
    while (at(p, TOK_OR)) {
        int line = p->cur.line, col = p->cur.column;
        advance(p);
        AstNode *rhs = parse_and_real(p);
        if (!rhs) return NULL;
        lhs = ast_binary_new(OP_OR, lhs, rhs, line, col);
    }
    return lhs;
}

/* ------------------------------------------------------------------ */
/*  Statement parsing                                                   */
/* ------------------------------------------------------------------ */
static AstNode *parse_statement(Parser *p);

/* when/otherwise arm bodies: one or more statements (blank lines skipped) */
static AstNode **parse_arm_body(Parser *p, int *out_n) {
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
    }
    if (n == 0) {
        perr(p, "expected at least one statement in arm body");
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
    int saw_otherwise = 0;

    /* one or more when arms */
    while (at(p, TOK_WHEN)) {
        int wline = p->cur.line, wcol = p->cur.column;
        advance(p); /* 'when' */
        AstNode *cond = parse_or(p);
        if (!cond) goto fail;
        expect(p, TOK_NEWLINE, "newline after condition");

        int n_body = 0;
        AstNode **body = parse_arm_body(p, &n_body);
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

    /* optional otherwise */
    if (at(p, TOK_OTHERWISE)) {
        saw_otherwise = 1;
        int oline = p->cur.line, ocol = p->cur.column;
        advance(p);
        expect(p, TOK_NEWLINE, "newline after 'otherwise'");
        int n_body = 0;
        AstNode **body = parse_arm_body(p, &n_body);
        if (!body) goto fail;
        AstNode *arm = ast_otherwise_new(body, n_body, oline, ocol);
        if (n_arms + 1 > cap) {
            cap = cap ? cap * 2 : 4;
            arms = (AstNode **)realloc(arms, (size_t)cap * sizeof(AstNode *));
        }
        arms[n_arms++] = arm;
    }
    (void)saw_otherwise;

    if (!expect(p, TOK_FINISH, "'finish'")) goto fail;
    if (!expect(p, TOK_CHOOSE, "'choose' after 'finish'")) goto fail;
    /* trailing newline is optional before EOF or next statement */
    if (at(p, TOK_NEWLINE)) advance(p);

    return ast_choose_new(arms, n_arms, line, col);

fail:
    for (int i = 0; i < n_arms; i++) ast_free(arms[i]);
    free(arms);
    return NULL;
}

static AstNode *parse_statement(Parser *p) {
    int line = p->cur.line, col = p->cur.column;

    if (at(p, TOK_HOLD) || at(p, TOK_VARY)) {
        int mutable_ = at(p, TOK_VARY);
        advance(p);
        if (!at(p, TOK_IDENT)) {
            perr(p, "expected variable name, found '%s'",
                 token_type_to_string(p->cur.type));
            return NULL;
        }
        char *name = strdup(p->cur.value.str_val); /* capture before consuming */
        advance(p);
        if (!expect(p, TOK_AS, "'as'")) { free(name); return NULL; }
        AstNode *init = parse_or(p);
        if (!init) { free(name); return NULL; }
        if (!expect(p, TOK_NEWLINE, "newline after declaration")) {
            free(name);
            ast_free(init);
            return NULL;
        }
        return ast_var_new(name, mutable_, init, line, col);
    }

    if (at(p, TOK_SET)) {
        advance(p);
        if (!at(p, TOK_IDENT)) {
            perr(p, "expected variable name, found '%s'",
                 token_type_to_string(p->cur.type));
            return NULL;
        }
        char *name = strdup(p->cur.value.str_val); /* capture before consuming */
        advance(p);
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

    if (at(p, TOK_INVOKE)) {
        advance(p);
        if (!at(p, TOK_IDENT)) {
            perr(p, "expected function name, found '%s'",
                 token_type_to_string(p->cur.type));
            return NULL;
        }
        char *name = strdup(p->cur.value.str_val); /* capture before consuming */
        advance(p);
        if (!expect(p, TOK_USING, "'using'")) { free(name); return NULL; }
        if (!expect(p, TOK_NEWLINE, "newline after invocation")) {
            free(name);
            return NULL;
        }
        return ast_invoke_new(name, line, col);
    }

    if (at(p, TOK_CHOOSE)) {
        return parse_conditional(p);
    }

    perr(p, "expected statement, found '%s'",
         token_type_to_string(p->cur.type));
    return NULL;
}

static AstNode *parse_function(Parser *p) {
    int line = p->cur.line, col = p->cur.column;
    expect(p, TOK_CRAFT, "'craft'");
    if (!at(p, TOK_IDENT)) {
        perr(p, "expected function name, found '%s'",
             token_type_to_string(p->cur.type));
        return NULL;
    }
    char *name = strdup(p->cur.value.str_val); /* capture before consuming */
    advance(p);
    if (!expect(p, TOK_NEWLINE, "newline after function header")) {
        free(name);
        return NULL;
    }

    AstNode *fn = ast_func_new(name, line, col);
    free(name);

    while (!at(p, TOK_FINISH) && !at(p, TOK_EOF)) {
        /* Skip blank lines inside the body. */
        if (at(p, TOK_NEWLINE)) {
            advance(p);
            continue;
        }
        AstNode *stmt = parse_statement(p);
        if (!stmt) {
            ast_free(fn);
            return NULL;
        }
        ast_add_body_stmt(fn, stmt);
    }

    if (!expect(p, TOK_FINISH, "'finish'")) { ast_free(fn); return NULL; }
    if (!expect(p, TOK_CRAFT, "'craft' after 'finish'")) { ast_free(fn); return NULL; }
    if (at(p, TOK_NEWLINE)) advance(p);
    return fn;
}

AstNode *parser_parse_program(Parser *p) {
    AstNode *program = ast_program_new();
    while (!at(p, TOK_EOF)) {
        if (at(p, TOK_NEWLINE)) {
            advance(p);
            continue;
        }
        if (!at(p, TOK_CRAFT)) {
            perr(p, "expected 'craft' declaration, found '%s'",
                 token_type_to_string(p->cur.type));
            ast_free(program);
            return NULL;
        }
        AstNode *fn = parse_function(p);
        if (!fn) {
            ast_free(program);
            return NULL;
        }
        ast_add_function(program, fn);
    }
    return program;
}
