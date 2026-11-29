# W for VS Code

[W](https://wlang.dev) is a small language with its own keywords that compiles to C. This extension
gives `.w` files:

- syntax colours
- errors as you type
- hover: a name's type, or a function's signature
- go to definition, into modules and the standard library too

It runs W's language server, `wlang lsp`, which comes with W:

    brew install moneyrudh/w/wlang

If `wlang` isn't on your `PATH`, set **W: Path** (`wlang.path`) in the settings.
