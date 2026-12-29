const vscode = require("vscode");
const path = require("node:path");
const { spawn } = require("node:child_process");

let output;
let statusBar;

function expandCompilerPath(value, workspaceFolder) {
    if (!workspaceFolder) return value;
    return value.replace(/\$\{workspaceFolder\}/g, workspaceFolder.uri.fsPath);
}

function getActiveSuruDocument() {
    const editor = vscode.window.activeTextEditor;
    if (!editor || editor.document.languageId !== "suru") {
        vscode.window.showWarningMessage("Open a .suru file before running a SURU command.");
        return undefined;
    }
    return editor.document;
}

async function prepareDocument(document) {
    if (document.isDirty) {
        const saved = await document.save();
        if (!saved) {
            vscode.window.showWarningMessage("Save the SURU file before running the compiler.");
            return false;
        }
    }
    return true;
}

function buildCompilerArguments(command, filePath, config) {
    if (command === "check") {
        return ["check", filePath];
    }

    const args = [command, filePath, `-O${config.get("optimization", 0)}`];

    if (config.get("boundedMode", false)) {
        args.push("--bounded");
        const limit = config.get("boundedStackLimit", 1048576);
        if (Number.isInteger(limit) && limit > 0) {
            args.push(`--bounded-stack-limit=${limit}`);
        }
    }

    return args;
}

async function executeSuru(command) {
    const document = getActiveSuruDocument();
    if (!document || !(await prepareDocument(document))) return;

    const config = vscode.workspace.getConfiguration("suru");
    const workspaceFolder = vscode.workspace.getWorkspaceFolder(document.uri);
    const cwd = workspaceFolder ? workspaceFolder.uri.fsPath : path.dirname(document.uri.fsPath);
    const compiler = expandCompilerPath(config.get("compilerPath", "suru"), workspaceFolder);
    const args = buildCompilerArguments(command, document.uri.fsPath, config);

    output.show(true);
    output.appendLine("");
    output.appendLine(`> ${compiler} ${args.map(quoteForDisplay).join(" ")}`);

    const child = spawn(compiler, args, {
        cwd,
        windowsHide: true,
        shell: false
    });

    child.stdout.setEncoding("utf8");
    child.stderr.setEncoding("utf8");
    child.stdout.on("data", data => output.append(data));
    child.stderr.on("data", data => output.append(data));

    child.on("error", error => {
        if (error.code === "ENOENT") {
            output.appendLine("");
            output.appendLine("SURU compiler was not found.");
            output.appendLine("Install/build SURU and add it to PATH, or set suru.compilerPath in Settings.");
        } else {
            output.appendLine("");
            output.appendLine(`Could not start SURU compiler: ${error.message}`);
        }
    });

    child.on("close", code => {
        output.appendLine("");
        output.appendLine(`[SURU ${command} exited with code ${code === null ? "unknown" : code}]`);
    });
}

function quoteForDisplay(value) {
    return `"${String(value).replace(/\\/g, "\\\\").replace(/"/g, '\\"')}"`;
}

function activate(context) {
    output = vscode.window.createOutputChannel("SURU");
    context.subscriptions.push(output);

    context.subscriptions.push(
        vscode.commands.registerCommand("suru.runFile", () => executeSuru("run")),
        vscode.commands.registerCommand("suru.checkFile", () => executeSuru("check")),
        vscode.commands.registerCommand("suru.buildFile", () => executeSuru("build")),
        vscode.commands.registerCommand("suru.showOutput", () => output.show(true))
    );

    statusBar = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Left, 10);
    statusBar.text = "$(play) Run SURU";
    statusBar.tooltip = "Run the active SURU file";
    statusBar.command = "suru.runFile";
    context.subscriptions.push(statusBar);

    const updateStatusBar = editor => {
        if (editor && editor.document.languageId === "suru") {
            statusBar.show();
        } else {
            statusBar.hide();
        }
    };

    context.subscriptions.push(
        vscode.window.onDidChangeActiveTextEditor(updateStatusBar)
    );
    updateStatusBar(vscode.window.activeTextEditor);
}

function deactivate() {
    if (statusBar) statusBar.dispose();
}

module.exports = { activate, deactivate };
