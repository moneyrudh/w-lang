// W for VS Code: starts W's language server (`wlang lsp`), which reports errors as you type and
// answers hover and go-to-definition. Colours come from syntaxes/w.tmLanguage.json.
const vscode = require("vscode");
const { LanguageClient } = require("vscode-languageclient/node");

let client;

function activate(context) {
    const command = vscode.workspace.getConfiguration("wlang").get("path") || "wlang";
    const server = { command, args: ["lsp"] };
    client = new LanguageClient(
        "wlang",
        "W",
        { run: server, debug: server },
        { documentSelector: [{ scheme: "file", language: "w" }, { scheme: "untitled", language: "w" }] }
    );
    client.start().catch((error) => {
        vscode.window.showErrorMessage(
            `W: couldn't start '${command} lsp' (${error.message}). Install wlang (brew install moneyrudh/w/wlang) ` +
            "or set wlang.path in the settings."
        );
    });
    context.subscriptions.push({ dispose: () => client && client.stop() });
}

function deactivate() {
    return client ? client.stop() : undefined;
}

module.exports = { activate, deactivate };
