# W Lang

A small language with indentation-based blocks that compiles to C.

W Lang includes a command-line compiler, a language server, and a raylib module for games.

## Quick start

Install with Homebrew. You also need a C compiler to build or run W programs.

```sh
brew install moneyrudh/w/wlang
```

Save this as `hello.w`:

```w
fun w(): num
    dec name: str = "W"
    log("Hello from", name)
    ret 0
```

Run it:

```sh
wlang hello.w
```

To build from a source checkout, install a C compiler, `make`, and `flex`, then run:

```sh
make
make install
```

The build produces `build/wlang`. Installation defaults to `/usr/local`; set `PREFIX` to change it.

## Usage

```sh
wlang build hello.w
wlang build hello.w --emit-c
wlang check hello.w
wlang --help
```

`build` creates an executable; `--emit-c` also keeps the generated C. `check` reports errors without writing output. The `run` command builds and runs a program, passes arguments after the `.w` file to it, and returns its exit code; omitting `run` does the same thing.

To play [Pong](examples/games/pong.w) from a source checkout, install raylib and run:

```sh
brew install raylib
wlang run examples/games/pong.w
```

Use W/S and the arrow keys for the paddles; Enter starts a new game.

See the [language reference](docs/LANGUAGE.md) for syntax and feature status, and [the example tour](examples/hello.w) for more W code.

## Configuration

| Variable | Default | Description |
| --- | --- | --- |
| `CC` | `cc` | C compiler for generated programs; `--cc` overrides it. |
| `WLANG_STDLIB` | Installed library or repository `stdlib/` | Overrides the standard-library directory. |

A `use` looks for a local module before the standard library. The raylib module requires raylib to be installed separately.

## Editors

The [VS Code extension](editors/vscode/README.md) provides highlighting, diagnostics, hover, and go to definition. Install its VSIX from the [latest release](https://github.com/moneyrudh/w-lang/releases/latest); set `wlang.path` if the compiler is not on your `PATH`. Other editors can use `wlang lsp`.

## Development

From a source checkout:

```sh
make test
make test-asan
make analyze
make fuzz
```

The tests cover language behavior and the compiler command. The sanitizer target runs language and driver tests; analysis requires clang, and fuzzing requires Python 3. CI runs tests on Linux and macOS; its raylib integration test runs on macOS and skips on Linux.

Compiler stages live in `src/`, standard modules in `stdlib/`, and tests in `tests/`. See the [roadmap](ROADMAP.md) and [design questions](DECISIONS.md) for planned work.

## License

MIT, see [LICENSE](LICENSE).
