# Bounded Memory Architecture (0.15)

Status: 0.15.0 foundation. Labels: Implemented / Prototype / Legacy
compatibility / Deferred / Not guaranteed.

## No general heap, no GC

The strict bounded path (`--bounded`) uses only approved storage sources and
links the bounded archive, not the legacy RC/COW heap runtime. No garbage
collector exists; cleanup is deterministic frame/region lifecycle. C
runtime/platform remain trusted native boundaries until audited/replaced.

## Four sources

- **Static** (documented; bounded static source support deferred): known/
  bounded size, validated init, static values cannot refer to shorter-lived
  storage, init/destruction ordering defined.
- **Bounded stack** (implemented for List of Int slice): fixed stack buffer
  per local binding, frame size accounted, no escape.
- **Fixed-capacity** (implemented prototype): List of Int with header
  `{len, cap}` + fixed element area; all mutation checks capacity/bounds;
  no realloc/rebuild; failed append leaves data/length intact.
- **Caller-supplied region** (prototype C runtime): caller buffer + aligned
  checked bump allocation, capacity/alignment/overflow checks, alive/lifetime
  validation, reset/destroy/reuse; raw region pointers not exposed to safe
  SURU source.

## Enforcement summary

- Compiler ownership + provenance/escape slice verifier in C and SURU
  verifier pipelines; bounded mode rejects unsupported types/ops and local
  storage escapes.
- Runtime kind/bounds/capacity/alignment checks and canonical deterministic
  failure messages; allocation probe/wrappers audit strict executions.
- Legacy 0.14 RC/COW runtime remains default compatibility path; bounded
  binaries clearly separated by `--bounded` and separate archive.

## Not guaranteed

Complete bounded migration of Text/Maps/Sets/nested values/globals/regions in
source; formal proof; security beyond documented memory-safety properties;
allocation-free operation outside the implemented slice. See
`legacy-runtime-transition-0.15.md` and `allocation-audit-0.15.md`.
