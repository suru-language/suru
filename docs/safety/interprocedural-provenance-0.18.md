# Interprocedural Provenance - Version 0.18

Status: implemented slice. Function summaries preserve backing-storage
origins across calls and modules.

## Call graph

Nodes are module functions in module order; imported module functions are
merged by the existing loader with qualified names (`module.fn`). Edges are
`IR_CALL` targets. Missing callees reject with `text-summary-unknown` when a
Text argument/result is involved (otherwise preserved `bounded-unsupported`).

## Summaries

For each function with a Text return, the summary records the complete set of
possible return origins: `static` and/or `parameter(i)` for Text parameter i.
`local`, iteration-scoped and unknown origins cannot appear in a verified
return summary. Summaries are computed in a deterministic module-order pass:
a Text-returning function's CFG is analyzed with the current summaries; its
return-origin union is accumulated monotonically until no summary changes
(iteration cap derived from the number of functions and Text parameters).

## Call substitution

At a Text-returning call, result origins = `{static}` if the summary includes
static, unioned with each argument's origins for every `parameter(i)` in the
summary. This preserves the backing-storage chain through arbitrary call
depths (`caller storage -> A param -> B param -> returned view -> caller
use`) without creating a new owner. A summary with an unresolved origin or an
argument with unknown provenance rejects (`unknown-storage` /
`text-summary-unknown`).

## Recursion

Recursive and mutually recursive calls use the same monotone summary
iteration; finite origin sets guarantee a fixed point if one exists. If the
iteration limit is exceeded or a Text-returning function ends with no
established origins, the program is rejected `text-recursive-summary-unknown`
(no base-case recursion fixture). Converging recursion (parameter-derived
base) is accepted and tested (`text_recursive_param`).

## Limits

Summaries only describe return origins; no interprocedural borrow parameters
beyond default borrowed Text parameters, no mutable/aliasing summaries, no
ownership transfer, no user-visible contracts. Summaries are recomputed per
verification stage.
