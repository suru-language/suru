# SURU Language Specification — Version 0.1

## 1. Overview

SURU is a general-purpose language with an English-like syntax. This specification describes version 0.1, which provides a minimal set of features: output, variables, arithmetic, comparisons, conditional selection, and zero-argument functions.

## 2. Lexical Elements

### 2.1 Whitespace and Line Termination

Spaces, tabs, and newlines are ignored except they separate tokens. Newline is significant as a statement terminator (see grammar). Multiple statements on the same line are not allowed.

### 2.2 Comments

Comments begin with the keyword `note{` and end with a matching `}`. Braces inside a comment must be balanced. Comments cannot nest. The entire comment is removed from the input by the lexer.

### 2.3 Identifiers

Identifiers consist of a letter or underscore (`_`) followed by zero or more letters, digits, or underscores. Case-sensitive.

```
identifier ::= [A-Za-z_][A-Za-z0-9_]*
```

### 2.4 Keywords and Reserved Words

The following are reserved keywords and cannot be used as identifiers:

```
hold       vary       set        craft      invoke
choose     when       otherwise  finish     show
give       repeat     using      to         as
plus       minus      times      divided    by
remainder  of         above      below      at
least      most       is         differs    from
and        or         not        true       false
```

Multi‑word operators (`divided by`, `remainder of`, `at least`, `at most`, `differs from`) consist of two keywords that must appear consecutively (with optional whitespace, but not a newline). The parser will combine them as a single grammatical operator.

### 2.5 Literals

#### Integer literals

One or more decimal digits.

```
integer ::= [0-9]+
```

#### Text literals

Text literals are delimited by `text{` and `}`. The braces must be balanced. Inside the text, the escape sequences `\\`, `\{`, and `\}` are recognized. Any other character is taken verbatim. The content may include newlines. The resulting value is a UTF‑8 string.

```
text ::= "text{" ( [^\{\}\\]+ | escape )* "}"
escape ::= "\\" [\\{}]
```

#### Boolean literals

`true` and `false`.

### 2.6 Statement Terminator

Each statement is terminated by a newline. The newline is not a token but acts as a delimiter in the grammar.

## 3. Syntax

The grammar is given in an extended BNF notation. Terminals are quoted. `NEWLINE` represents a line break.

### 3.1 Program

```
program ::= function* main_function function*
main_function ::= "craft" "main" NEWLINE statement* "finish" "craft"
```

A program must contain exactly one `main` function, which is the entry point. Other functions may be defined before or after `main`.

### 3.2 Functions

Version 0.1 functions have no parameters and no return type.

```
function ::= "craft" identifier NEWLINE statement* "finish" "craft"
```

Invocation:

```
call ::= "invoke" identifier "using"
```

The `using` keyword is required even when there are no arguments.

### 3.3 Statements

```
statement ::= declaration
            | assignment
            | show
            | give
            | call
            | conditional
            | NEWLINE   // empty statement

declaration ::= ("hold" | "vary") identifier "as" expression NEWLINE
assignment ::= "set" identifier "to" expression NEWLINE
show ::= "show" expression NEWLINE
give ::= "give" expression NEWLINE
call ::= "invoke" identifier "using" NEWLINE
conditional ::= "choose" NEWLINE when+ otherwise? "finish" "choose" NEWLINE
when ::= "when" expression NEWLINE statement+
otherwise ::= "otherwise" NEWLINE statement+
```

### 3.4 Expressions

Precedence levels from lowest to highest:

| Level | Operators                           | Associativity |
|-------|-------------------------------------|---------------|
| 1     | `or`                                | left          |
| 2     | `and`                               | left          |
| 3     | equality (`is`, `differs from`)     | non-assoc     |
| 4     | relational (`above`, `below`, `at least`, `at most`) | non-assoc |
| 5     | additive (`plus`, `minus`)           | left          |
| 6     | multiplicative (`times`, `divided by`, `remainder of`) | left   |
| 7     | unary (`not`, `minus`)               | right         |
| 8     | primary                             | –             |

Note: `minus` serves both as unary negation and binary subtraction. The lexical token is the same; the parser distinguishes by context.

```
expression ::= or_expr

or_expr ::= and_expr ( "or" and_expr )*
and_expr ::= equality_expr ( "and" equality_expr )*
equality_expr ::= relational_expr ( equality_op relational_expr )?
equality_op ::= "is" | "differs from"
relational_expr ::= additive_expr ( relational_op additive_expr )?
relational_op ::= "above" | "below" | "at least" | "at most"
additive_expr ::= multiplicative_expr ( additive_op multiplicative_expr )*
additive_op ::= "plus" | "minus"
multiplicative_expr ::= unary_expr ( multiplicative_op unary_expr )*
multiplicative_op ::= "times" | "divided by" | "remainder of"
unary_expr ::= ( "not" | "minus" )* primary
primary ::= integer
           | text
           | "true"
           | "false"
           | identifier
           | "(" expression ")"
```

## 4. Semantics

### 4.1 Types

SURU 0.1 has three types:
- `Int`: 64‑bit signed integers.
- `Text`: immutable UTF‑8 strings.
- `Bool`: boolean values `true` or `false`.

### 4.2 Type Rules

- Arithmetic operators (`plus`, `minus`, `times`, `divided by`, `remainder of`) work only on `Int` operands and produce `Int`.
- Comparison operators (`above`, `below`, `at least`, `at most`) work only on `Int` and produce `Bool`.
- Equality operators (`is`, `differs from`) work on operands of the same type and produce `Bool`.
- Logical operators (`and`, `or`, `not`) work only on `Bool` and produce `Bool`.
- The `show` statement accepts any type and prints a textual representation followed by a newline.
- Variables are declared with an initializer; their type is inferred from the initializer and is immutable (`hold`) or mutable (`vary`).
- Assignments to mutable variables must have the same type as the variable.
- Functions in 0.1 are void (no return value). The `give` statement is reserved for future use.

### 4.3 Scoping

Each function body and each `choose` body creates a new scope. Variables are visible from their point of declaration to the end of the enclosing scope. Shadowing is allowed.

## 5. Built-in Functions

None in version 0.1.

## 6. Examples

See `examples/` directory.
