# Bootstrap manifest (0.10)

The canonical bootstrap source is `compiler/selfhost/units.driver.manifest`.

## Role

The manifest lists, one path per line (blank lines and `#` comments ignored),
every SURU source unit that makes up the integrated driver. The bootstrap
concatenates them in order:

    for unit in manifest:
        write "note{ unit: <unit> }"
        append <unit>
        append newline

The result, `build/bootstrap/combined.suru`, is deterministic: same manifest,
same bytes. Duplicate units are rejected by the bootstrap script.

## Why a single file

The self-hosted driver takes one entry file. Concatenating the manifest union
lets B0/B1/B2 process the *whole compiler* as one program without changing the
driver's CLI. Units are self-contained definitions (weaves, globals), so the
union is a valid program.

## Units

The manifest currently lists 32 units spanning the driver entry, lexer,
parser, semantic analyzer, IR model/lowering, verifier, optimizer, SIR
emitter, and the supporting text/collection utilities. See the manifest file
for the exact list; it evolves with the compiler.

## Invariants

- Every unit exists (missing unit -> bootstrap fails).
- No duplicates (duplicate -> bootstrap fails).
- Manifest order is stable and versioned; reordering changes the combined
  bytes and must be treated as a compiler-source change.
- The manifest union must be a valid SURU program (B0 builds it).
