# SURU Language Support for Visual Studio Code

Official Visual Studio Code language support for [SURU](https://github.com/suru-language/suru).

**Version:** 0.1.0  
**Language:** SURU 0.19.0  
**File extension:** `.suru`

## Features

- Recognizes `.suru` files.
- TextMate syntax highlighting based on the current SURU lexer keywords.
- SURU-aware indentation, bracket matching and `note{...}` block comments.
- Snippets for common SURU constructs.
- Run, check and build commands using the installed SURU compiler.
- A status-bar **Run SURU** command when a SURU file is active.

This first release provides syntax-level editor support and compiler command integration. It does not yet provide IntelliSense, semantic diagnostics, go-to-definition or debugging.

## Requirements

Install/build the SURU compiler and make the `suru` executable available on your PATH.

The current compiler build requirements are documented in the main repository README. The compiler currently targets LLVM 21.

If the compiler is built in the repository at `build/compiler/suru`, set:

```json
{
  "suru.compilerPath": "${workspaceFolder}/build/compiler/suru"
}
```

On Windows, use the actual executable path, including `.exe`, if applicable.

## Commands

Open a `.suru` file and use the Command Palette:

| Command | Compiler invocation |
|---|---|
| SURU: Run File | `suru run <file> -O0` |
| SURU: Check File | `suru check <file>` |
| SURU: Build File | `suru build <file> -O0` |
| SURU: Show Output | Opens the SURU output channel |

The optimization level is configurable as `suru.optimization` (0 or 1). Bounded mode can be enabled with `suru.boundedMode`; when enabled, the configured `suru.boundedStackLimit` is passed to `run` and `build`.

Compiler output is shown in the **SURU** Output channel. The extension saves the active file before invoking the compiler.

## Settings

| Setting | Default | Description |
|---|---:|---|
| `suru.compilerPath` | `suru` | Compiler executable or path. Supports `${workspaceFolder}`. |
| `suru.optimization` | `0` | Optimization level: 0 or 1. |
| `suru.boundedMode` | `false` | Pass `--bounded` to run/build. |
| `suru.boundedStackLimit` | `1048576` | Bounded stack limit in bytes. |

## Try it

Create `hello.suru`:

```suru
show text{Hello, SURU!}
```

Run **SURU: Run File** or click **Run SURU** in the status bar.

## Development

This extension intentionally has no runtime npm dependencies.

From this directory:

```bash
npm run check:json
```

To package it locally, install the VS Code extension packaging tool and run:

```bash
npm install --global @vscode/vsce
vsce package
```

Install the generated VSIX using **Extensions: Install from VSIX...** in VS Code.

## Current limitations

- No language server or semantic IntelliSense yet.
- No compiler diagnostics are mapped to editor squiggles yet.
- No debugger integration.
- The extension requires a separately installed SURU compiler.
- The grammar is an editor approximation of the compiler lexer; compiler validation remains authoritative.

## License

MIT. See [LICENSE](./LICENSE).
