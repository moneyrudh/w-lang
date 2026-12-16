# W Lang

A small language with indentation-based blocks that compiles to C.

W Lang translates `.w` files to C and uses a C compiler to build executables. It includes a command-line compiler, a language server, and a raylib module for games.

## Quick start

Install with Homebrew:

```sh
brew install moneyrudh/w/wlang
```

You also need a C compiler to build or run W programs. Save this example as `squares.w`:

```w
fun square(n: num): num
    ret n * n

fun w(): num
    dec i: num = 0
    loop while i < 3
        i = i + 1
        dec sq: num = square(i)
        log(i, "squared is", sq)
    ret 0
```

Run it:

```sh
wlang squares.w
```

From a source checkout, you can build and install instead. This requires a C compiler, `make`, and `flex`:

```sh
make
make install
```

The build produces `build/wlang`. Installation puts the compiler under `/usr/local/bin` and the standard library under `/usr/local/share/wlang/lib` by default; set `PREFIX` to change the installation prefix.

## Usage

### Build or check a program

```sh
wlang build hello.w
wlang build hello.w --emit-c
wlang check hello.w
```

`build` creates an executable named `hello`; `--emit-c` also keeps `hello.c`. `check` reports errors without writing output. The `run` command builds and runs a program, passes arguments after the `.w` file to it, and returns its exit code. Omitting `run` does the same thing, as in Quick start.

Use `-o` with `build` to choose the executable path, or `--cc` with `run` or `build` to choose the C compiler. See the full options with:

```sh
wlang --help
```

### Run the Pong example

From a source checkout, install raylib and run the game:

```sh
brew install raylib
wlang run examples/games/pong.w
```

The left paddle uses W/S and the right uses the arrow keys. The first to five wins; Enter starts another game. The raylib module requires raylib to be installed.

## Language

W uses `fun w()` as the program entry point, `dec` for variables, and indentation for blocks. Its types include `num`, `real`, `chr`, `str`, `bool`, `vec[T]`, and user-defined `pod` types. The compiler loads modules, checks the program, and generates C.

See [the language reference](docs/LANGUAGE.md) for syntax and feature status, and [the example tour](examples/hello.w) for functions, conditionals, and loops.

## Configuration

| Variable | Default | Description |
| --- | --- | --- |
| `CC` | `cc` | C compiler used for generated programs; `--cc` overrides it. |
| `WLANG_STDLIB` | Installed library or repository `stdlib/` | Overrides the standard-library directory. |

A `use` first looks for a local module, then in the standard library. The `raylib` module is included in the standard library, but its external raylib dependency must be installed separately.

## Editors

The [VS Code extension](editors/vscode/README.md) provides syntax highlighting, diagnostics, hover, and go to definition. Install the VSIX from the [latest release](https://github.com/moneyrudh/w-lang/releases/latest). If the compiler is not on your `PATH`, set `wlang.path` in VS Code.

Other editors with a language server client can use `wlang lsp` for `.w` files.

## Development

From a source checkout:

```sh
make test
make test-asan
make analyze
make fuzz
```

`make test` runs unit, language, and driver tests. `make test-asan` runs the language and driver tests with AddressSanitizer and UBSan. `make analyze` requires clang; `make fuzz` uses Python 3 and the sanitizer build. CI runs tests on Linux and macOS, plus static analysis and fuzzing on Linux. The raylib integration test is skipped on Linux in CI and covered on macOS.

| Path | Purpose |
| --- | --- |
| `src/main.c` | Command-line entry point |
| `src/driver/` | Compilation pipeline, C toolchain, and editor support |
| `src/lexer/`, `src/parser/` | Lexing, indentation handling, and parsing |
| `src/checker/`, `src/codegen/` | Semantic checks and C generation |
| `src/runtime/`, `stdlib/` | Runtime helpers and standard modules |
| `tests/` | Language, unit, driver, editor, and fuzz tests |

See [the roadmap](ROADMAP.md) and [design questions](DECISIONS.md) for planned work.

## License

MIT, see [LICENSE](LICENSE).
