#ifndef SURU_PARSER_H
#define SURU_PARSER_H

#include "suru/lexer.h"
#include "suru/ast.h"

typedef struct Parser Parser;

Parser *parser_open(const char *file_name);
void parser_close(Parser *p);

/* Parse a full program. Returns AST_PROGRAM node or NULL on error.
 * On error, parser_error() returns the message and parser_error_line/column()
 * the location. */
AstNode *parser_parse_program(Parser *p);

const char *parser_error(const Parser *p);
int parser_error_line(const Parser *p);
int parser_error_column(const Parser *p);

#endif /* SURU_PARSER_H */
