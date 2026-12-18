# SURU Language Specification - Version 0.9

**Status:** In development (`0.9.0-dev`). Everything in `spec-0.7.md` and
`modules-spec-0.8.md` remains in force except where this document adds to it.

0.9.0 adds process builtins. Their purpose is to let a SURU program act as a
command-line tool (an integrated compiler driver in particular): read its
arguments, test for files, and exit with a chosen status.

## 1. Process builtins

Four builtins are reserved words. They are ordinary invocations, so they use
the same `invoke ... using ...` syntax as other builtins.

| Builtin | Signature | Result |
|---|---|---|
| `argument_count` | `invoke argument_count using` | `Int` |
| `argument` | `invoke argument using <index>` | `Text` |
| `fail_with` | `invoke fail_with using <code>, <message>` | `Nothing` (statement only) |
| `file_exists` | `invoke file_exists using <path>` | `Bool` |

### 1.1 `argument_count`

Returns the number of **user** arguments. The program path (`argv[0]`) is not
counted. A program started with no extra arguments sees `0`.

```suru
choose
    when (invoke argument_count using) is 0
        show text{no arguments}
finish choose
```

- Exactly zero arguments; anything else is `call_arity`.
- Usable in any expression position; result type is `Int`.

### 1.2 `argument`

Returns user argument `index` as `Text`. Indices are 0-based and exclude the
program path: argument `0` is the first value after the program name.

```suru
hold entry as invoke argument using 0
```

- Exactly one argument of type `Int`; a non-`Int` index is `argument_type`.
- Out of range (negative, or `>= argument_count`) is a **defined runtime
  error**: the program writes
  `argument index <i> out of range for <n> argument(s)` to stderr and exits
  with status 1. This matches list/Text index errors.
- The returned `Text` is a new owned value; the argument is validated as UTF-8
  at conversion time.

### 1.3 `fail_with`

Terminates the program with a chosen exit status and a message on stderr.

```suru
invoke fail_with using 2, text{usage: suru <file>}
```

- Exactly two arguments: `code` must be `Int`, `message` must be `Text`.
- Semantics: flush stdout, write `message` followed by a single newline to
  stderr, then exit with `code` (low 8 bits of the exit status on POSIX).
- `fail_with` returns `Nothing` and may only appear as a statement. Using it
  in a value position (for example inside `show` or a `hold` initializer) is a
  compile-time error: `fail_with does not return a value`.
- Nothing after a `fail_with` statement in the same block runs, but the
  compiler does not require the following statements to be absent; unreachable
  code is simply never executed.

### 1.4 `file_exists`

Tests whether a path can be opened for reading.

```suru
choose
    when invoke file_exists using text{main.suru}
        show text{found}
finish choose
```

- Exactly one argument of type `Text`; a non-`Text` path is `argument_type`.
- Returns `true` when the file can be opened for reading and `false` otherwise
  (missing file, permission denied, directory, or a path containing a NUL).
- Never traps; this is the only builtin that inspects the filesystem without a
  defined error path.

## 2. Program entry and arguments

- The native entry point is emitted as `int main(int argc, char **argv)`.
- The runtime records `argc`/`argv` once at startup
  (`suru_runtime_set_args`) and exposes the user arguments through
  `suru_args_count` and `suru_arg_text`.
- SURU functions and the implicit top-level entry keep zero parameters. User
  arguments are only reachable through the builtins above, so existing
  programs are unaffected.
- `argv[0]` is the program path and is never exposed as a user argument.

## 3. Reserved words

0.9.0 adds `argument_count`, `argument`, `fail_with`, and `file_exists` to the
reserved words. They can no longer be used as identifiers. `argument` is a
full word (unlike `at`, it is not an operator).

## 4. Errors

All four builtins are checked by the semantic analyzer before lowering:

| Situation | Class |
|---|---|
| Wrong number of arguments | `call_arity` |
| Wrong argument type | `argument_type` |
| `fail_with` used as a value | `nothing_value` |
| `argument` index out of range | runtime error (exit 1) |

`argument_count` has no runtime error. `file_exists` never fails at runtime.

## 5. Compatibility

Programs that do not use the new builtins behave exactly as in 0.8.0: the
entry signature change is internal to the backend wrapper, and the canonical IR
of every 0.8.0 program is byte-identical.
