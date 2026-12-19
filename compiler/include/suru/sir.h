#ifndef SURU_SIR_H
#define SURU_SIR_H

#include "suru/ir.h"

/*
 * SIR 1 — SURU IR interchange format (see docs/ir/sir-interchange-1.md).
 *
 * A line-oriented, field-oriented text format that carries a whole IR module
 * through the C verifier, optimizer, and backend without the C front end.
 *
 * The format has exactly one writer (the self-hosted SURU writer,
 * compiler/selfhost/sir/writer.suru) and two readers (the SURU reader and
 * this C adapter), so the two sides cannot drift into producing different
 * dialects.
 */

/* Parse SIR 1 text from `path` into a module.
 * Returns the module, or NULL on failure with a message in *err_out
 * (malloc'ed; caller frees). Parsing is strict: the reader never repairs
 * malformed input. */
IrModule *sir_read_file(const char *path, char **err_out);

#endif /* SURU_SIR_H */
