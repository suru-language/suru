# SURU for VS Code Roadmap

This roadmap is for the editor integration. It does not change the language
release roadmap.

## 0.1.0 — Initial language support

- [x] Register `.suru` files.
- [x] TextMate syntax highlighting.
- [x] Bracket matching, indentation and comment configuration.
- [x] Starter snippets.
- [x] Run, check and build commands using the installed compiler.
- [x] Compiler path and optimization settings.
- [x] Output channel and Run status-bar action.
- [x] Basic manifest, grammar, snippet and JavaScript validation script.
- [ ] Manual VS Code installation and platform testing.
- [ ] Package and verify a VSIX.

## 0.2.0 — Diagnostics foundation

- [ ] Specify stable compiler diagnostic codes and source ranges.
- [ ] Add a machine-readable diagnostics interface to the compiler.
- [ ] Map compiler diagnostics to VS Code Problems.
- [ ] Add tests for line/column conversion and file paths with spaces.
- [ ] Test compiler-not-found and compiler-failure behavior.

## 0.3.0 — SURU language server

- [ ] Implement the editor-independent LSP process.
- [ ] Add document open/change/close synchronization.
- [ ] Publish compiler-consistent diagnostics.
- [ ] Test the server without VS Code.

## 0.4.0 — Language intelligence

- [ ] Keyword and declaration completion.
- [ ] Hover for types, functions and builtins.
- [ ] Document symbols and outline.
- [ ] Module-aware go to definition and references.
- [ ] Semantic tokens.

## 0.5.0 — Project experience

- [ ] SURU project creation command.
- [ ] Official project templates and example selection.
- [ ] Workspace tasks for check, build and test.
- [ ] Documented toolchain discovery and configuration.

## 0.6.0 — Debugging

- [ ] Define compiler/runtime debug information requirements.
- [ ] Design a Debug Adapter Protocol implementation.
- [ ] Breakpoints, stepping and variable inspection after runtime support exists.

## 1.0.0 — Stable editor support

- [ ] Compatibility and regression test suite.
- [ ] Linux, macOS and Windows validation.
- [ ] Accessibility and keyboard navigation review.
- [ ] Published installation, configuration and troubleshooting guides.
- [ ] Marketplace release and versioning policy.

## Release rule

Do not publish a milestone as stable until its acceptance tests pass. Features
not implemented by the compiler must not be simulated or advertised as
available by the extension.
