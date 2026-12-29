"use strict";

const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const { spawnSync } = require("node:child_process");

const extensionRoot = path.resolve(__dirname, "..");
const repositoryRoot = path.resolve(extensionRoot, "../..");

function readJson(relativePath) {
    const absolutePath = path.join(extensionRoot, relativePath);
    assert.ok(fs.existsSync(absolutePath), `Missing required file: ${relativePath}`);
    return JSON.parse(fs.readFileSync(absolutePath, "utf8"));
}

const manifest = readJson("package.json");
const grammar = readJson("syntaxes/suru.tmLanguage.json");
const snippets = readJson("snippets/suru.json");
const languageConfiguration = readJson("language-configuration.json");

assert.equal(manifest.name, "suru-vscode");
assert.equal(manifest.version, "0.1.0");
assert.equal(manifest.license, "MIT");
assert.ok(manifest.engines && manifest.engines.vscode, "VS Code engine compatibility must be declared");

const language = manifest.contributes.languages.find(item => item.id === "suru");
assert.ok(language, "The SURU language must be registered");
assert.ok(language.extensions.includes(".suru"), "The .suru extension must be registered");
assert.equal(grammar.scopeName, "source.suru", "The grammar scope must match the manifest");

for (const resource of [
    language.configuration,
    manifest.contributes.grammars.find(item => item.language === "suru").path,
    manifest.contributes.snippets.find(item => item.language === "suru").path
]) {
    assert.ok(fs.existsSync(path.join(extensionRoot, resource)), `Missing contributed resource: ${resource}`);
}

assert.ok(languageConfiguration.brackets.some(pair => pair[0] === "{" && pair[1] === "}"));
assert.ok(snippets["Hello, SURU"], "The hello snippet must be present");
assert.ok(snippets["Repeat each"], "The repeat-each snippet must be present");
assert.ok(snippets["Repeat each"].body.join("\\n").includes("repeat each"));

const extensionSourcePath = path.join(extensionRoot, "src", "extension.js");
assert.ok(fs.existsSync(extensionSourcePath), "The extension entry point must exist");
const extensionSource = fs.readFileSync(extensionSourcePath, "utf8");

for (const command of manifest.contributes.commands) {
    assert.ok(
        extensionSource.includes(`registerCommand("${command.command}"`),
        `Command is declared but not registered: ${command.command}`
    );
}

assert.ok(extensionSource.includes('shell: false'), "Compiler processes must not be started through a shell");

const lexerPath = path.join(repositoryRoot, "compiler", "src", "lexer", "lexer.c");
assert.ok(fs.existsSync(lexerPath), "Cannot find the compiler lexer keyword table");
const lexerSource = fs.readFileSync(lexerPath, "utf8");
const keywordNames = [...lexerSource.matchAll(/^\\s*\\{"([^"]+)",\\s*TOK_/gm)].map(match => match[1]);
const grammarSource = fs.readFileSync(path.join(extensionRoot, "syntaxes", "suru.tmLanguage.json"), "utf8");
const missingKeywords = keywordNames.filter(keyword => !grammarSource.includes(keyword));
assert.deepEqual(missingKeywords, [], `Syntax grammar is missing compiler keywords: ${missingKeywords.join(", ")}`);

const syntaxCheck = spawnSync(process.execPath, ["--check", extensionSourcePath], {
    encoding: "utf8"
});
assert.equal(
    syntaxCheck.status,
    0,
    `extension.js syntax check failed:\\n${syntaxCheck.stdout || ""}${syntaxCheck.stderr || ""}`
);

console.log("SURU VS Code extension checks passed.");
console.log(`Validated ${keywordNames.length} lexer keywords and ${manifest.contributes.commands.length} commands.`);
