# W Lang Transpiler

## What This Is
A transpiler that converts W Lang (`.w` files) into C code. The pipeline is: **Lexer → Parser → (untyped AST) → Checker → (typed AST) → Code Generator → `.c` output file**. Each stage runs only if the stages before it reported no errors. The `wlang` command wraps it: it then compiles the C with the system C compiler and, for `wlang run`, runs the result.

## How It Works
Each stage is a folder under `src/`. Its public API is one header in `include/` (`lexer.h`, `parser.h`, `checker.h`, `codegen.h`); helpers shared only inside the stage go in `src/<stage>/internal.h`. Other stages must not include another stage's `internal.h`.

- `src/main.c` — The `wlang` command: parses arguments and runs `run` / `build` / `check` (`include/version.h` holds the version)
- `src/driver/` — What the commands are built from (`include/driver.h`):
  - `pipeline.c` — `transpile()`: lex → parse → check → codegen, including registry setup. It parses the main file, then every module its `use` lines name (each file once: next to the file, else in the standard library, `resolve_module()`), and merges their functions, globals and pods into one program
  - `ide.c` — `wlang ide-info`: a file's errors and every name's type and declaration, as JSON, for editors (`analyze()` in pipeline.c runs the stages without codegen, on unsaved text; the lexer tracks columns and the checker records what each name resolves to)
  - `lsp.c` — `wlang lsp`: a language server over stdin / stdout. It keeps each open file's text and runs `wlang ide-info` on it (a fresh process) on every change, to publish errors and answer hover and go-to-definition
  - `toolchain.c` — Calling the C compiler (`$CC`, else `cc`) with the program's `ext lib` libraries (flags from `pkg-config`, else `-lname`), running the program, temp directories
- `src/core/ast.c` — AST node creation and memory management (`include/ast.h`). Constructors only build nodes; they never look names up or report errors. `include/types.h` holds the shared enums: `TokenType`, `DataType`, `NodeType`, `OperatorType`, plus shared structs
- `src/core/user_types.c` — Types a program defines (pods) or builds (`vec[T]`), numbered from `TYPE_USER_BASE` so they're still a `DataType` (`include/user_types.h`). The type registry's lookups fall back to it
- `src/core/names.c` — Module-qualified names (`include/names.h`): what a module defines is named `module.name` (`lib.util.speed`, the module being its path from the main file's folder); the parser qualifies a module's own declarations, calls and types, the checker resolves a module's globals, and `name_for_c()` turns qualified names into C names that can't collide with plain ones
- `src/core/diagnostics.c` — `report_error(line, fmt, …)` and `error_count()`, used by every stage (`include/diagnostics.h`). `diagnostics_set_module()` makes errors name a module's file
- `src/language/` — W's definition as tables, no stage logic:
  - `token_registry.c` — Map-backed registry of all token metadata (display names, lexemes, categories)
  - `type_registry.c` — Map-backed registry mapping W Lang types to C types, format specifiers, defaults
  - `operators.c` — Table mapping operator tokens (symbol and word forms) to `OperatorType`, plus operator categories
- `src/lexer/` — `lexer.l` is the flex rules (scanner is `raw_yylex()`, generated into `build/lexer.c`, never committed). `layout.c` is the `yylex()` wrapper that turns newlines + indentation into `NEWLINE` / `INDENT` / `DEDENT` (like Python's tokenizer) and sets `token_line`
- `src/parser/` — Recursive descent parser. Syntax only: no scopes, no types
  - `parser.c` — Token handling (`eat`), errors, blocks, `parse_statement()` dispatch, top level
  - `expressions.c` — Precedence chain and operands
  - `statements.c` — Variable declarations, assignment, `log`, type specifiers
  - `functions.c` — Definitions, parameters, calls, `ret`
  - `control_flow.c` — `say`/`when`/`lest`/`elf`/`nor`/`else`, `loop` (also `loop x in v`), `skip`/`stop`
- `src/checker/` — Semantic analysis. `check_program()` declares every function first (so calls can precede definitions), then checks each body: resolves names, fills in types, reports type errors
  - `checker.c` — Entry point, the two passes, entry point check
  - `expressions.c` — `check_expression()`: sets `node->expr_type`
  - `statements.c` — `dec`, assignment, `log`, blocks (`check_block()` opens a scope)
  - `functions.c` — Signatures, bodies and return checks, calls (argument count and types), `ext fun` signatures (what can cross to C)
  - `control_flow.c` — Conditions, loops, `skip`/`stop` placement
  - `scopes.c` — Scoped variable table (`push_scope`/`pop_scope`) and function table
  - `pods.c` — Pod declarations (fields, cycles), unknown type names, field access, pod values
  - `refs.c` — `ref` arguments: what can be passed, and a variable passed with ref (or changed by a vec's add / pop) used nowhere else in its statement
  - `vecs.c` — Vec values (their item type from where they go: `check_expression_expecting()`), `v[i]`, `v.len`, add / add_front / pop / pop_front
  - `types.c` — Pure type rules (`compare_types`, `can_convert_type`, `operation_type`); no AST, no printing
- `src/codegen/` — Walks the AST and emits C via `fprintf`:
  - `codegen.c` — `generate()` dispatch and the program layout (includes, forward declarations, `w()` last)
  - `expressions.c`, `statements.c`, `functions.c`, `control_flow.c` — One file per kind of construct
  - `formatters.c` — Helpers for emitting C constructs (mangling, signatures, casts, operators, indentation)
  - `arithmetic.c` — The always-emitted runtime: call frames for traces (`W__push` / `W__pop` / `W__runtime_error`), checked `W__div` / `W__mod`, and the wrap-around forms of `num` arithmetic (D11). Every W function but `main()` takes the caller's line as a hidden first parameter (`int W__line`); every call passes it, and every way out of a function pops its frame
  - `pods.c` — Pod structs (in dependency order), compound literals, field access, a print function per pod for `log`, and copy / free / set / temp functions for pods that own text (a `str` field, here or deeper)
  - `vecs.c` — A C type and functions per `vec[T]`: a reference-counted ring buffer, copied on the first change to a shared one (D14), with bounds checks that stop the program with a trace
  - `strings.c` — String memory (D2): the small runtime emitted into programs that use `str`, and the bookkeeping for which `str` variables are alive, so blocks, `ret`, `stop` and `skip` free them. A vec, and a pod that owns a `str` or `vec`, is handled exactly like a `str` (`type_owns_memory()`). Any new statement that leaves a block early, or new place a `str` can be stored, must go through it
  - `c_syntax.h` — `#define` constants for all C syntax strings (keywords, operators, punctuation, escapes)
- `site/` — The website (wlang.dev): static HTML/CSS and a small highlighter script, published to GitHub Pages by `.github/workflows/pages.yml` whenever it changes on `develop`. Every complete W program in it is run by `tests/driver/test.sh`
- `src/util/map.c` — Generic hashmap used internally by the registries
- `src/util/json.c` — A small JSON reader and writer (`include/util/json.h`), for the language server
- `editors/vscode/` — The VS Code extension: a TextMate grammar, language settings, and a client that starts `wlang lsp` (`npm install && npx @vscode/vsce package` makes the `.vsix`). Tested through `tests/lsp/client.py`, which talks to `wlang lsp` as an editor does
- `src/runtime/` — Helpers for generated programs (not yet linked into them)
- `stdlib/` — The standard library (`use raylib`): W modules, each optionally with a C helper of the same name compiled with the program. `make install` puts it in `share/wlang/lib`; `standard_library_dir()` (toolchain.c) finds it next to the binary

## Goal
W Lang should feel like a modern, expressive language while transpiling cleanly to C. Keywords should be creative and intentional — not just copies of C/Java/Python. The language should have its own identity.

## Code Style & Conventions

### Reading Files
- Never read entire files unless necessary. Read specific functions, specific line ranges, or whatever is relevant to the current task.
- But don't be so conservative that you miss context or rewrite something that already exists. If unsure, read more.

### Dynamic Over Hardcoded
- Avoid raw string `fprintf` calls in codegen whenever possible.
- C syntax strings belong in `src/codegen/c_syntax.h` as `#define` constants (e.g., `C_IF`, `C_ASSIGN`, `C_SEMICOLON_NL`).
- Use the formatter helpers in `src/codegen/formatters.c` for emitting structured C constructs.
- If a string is used more than once in codegen, it should be a constant or a helper function.
- The registries (`token_registry`, `type_registry`) are map-backed. New tokens/types should be registered there, not handled via ad-hoc switch statements.

### C Conventions
- **Warnings are errors.** Our sources build with `-Wall -Wextra -Werror` (flex's generated scanner only gets `-Wno-sign-compare`). Fix the cause; don't silence a warning without a comment saying why.
- **Ownership is written down.** A function that takes ownership of a pointer argument says so in a comment ("takes ownership of name"), and so does one that copies ("copies name"). Strings from the lexer (`yylval.string`) belong to the lexer and are replaced on the next token: copy what you keep.
- **Every allocation is freed or owned by something that is.** AST memory is freed by `free_ast()`; error paths free what they built before returning (`free_parameters()`, `free(name)`). Leaks fail CI (LeakSanitizer on Linux), except after "Too many errors", which calls `exit()` while the AST is still reachable. Syntax errors no longer exit, so their paths must free what they drop.
- **No fixed-size buffers for user text.** Use `snprintf` with the real size, or allocate. No `sprintf`, `strcpy`, `strcat`.
- **Check allocations** where failure matters, or use the `new_node()` pattern (exit with "Out of memory").
- `make analyze` (clang static analyzer) must report nothing; treat its findings as bugs.

### Name Mangling
- All W Lang identifiers are mangled in the output: `W__name_v` for variables, `W__name_f` for functions.
- The entry point `w()` maps to C `main()`.

### AST Pattern
- Each new language construct needs: a `NodeType` enum value, a union member in `ASTNode`, a `create_*_node()` function, and a `free_ast()` case.
- Nodes are linked via `node->next` for statement lists. Every `create_*_node()` must set `next = NULL`.
- The checker stores every resolved type on the node (`expr_type`, `target_type`). Its scopes are gone by the time codegen runs, so codegen reads those fields and never looks names up.
- `node->location.line` is the line the construct starts on (set from `current_location()` in the parser). Checker errors are reported on it.

### Parser Pattern
- Expression parsing uses recursive descent with precedence levels: `parse_expression()` → `parse_or()` → `parse_and()` → `parse_equality()` → `parse_comparison()` → `parse_additive()` → `parse_term()` → `parse_factor()`, all built on `parse_binary_level()`.
- Statement parsing is in `parse_statement()` (`src/parser/parser.c`) with a switch on the current token. Each construct lives in the file for its kind (`statements.c`, `functions.c`, `control_flow.c`, …) and `parse_statement()` routes to it. Declare cross-file parser functions in `src/parser/internal.h`, not `include/parser.h`.
- Statements end with `expect_end_of_statement()` (consumes `NEWLINE`). Indented bodies use `parse_block()`.
- The parser reports only syntax errors, with `parser_error()` (the current token's line). Anything about names or types belongs in the checker.
- **Panic mode:** each statement reports at most one syntax error (`parser_error()` is silent once `in_panic()`), then `parse_block()` / `parse()` call `recover()`, which skips to the next line (and still parses the statement's indented body). `eat()` reports a mismatch and returns `false` without consuming, so parsing functions must never loop on a token they don't consume, and must free what they built when they give up. Unclosed brackets are found by the lexer (`lexer_unclosed_bracket()`) and reported by the parser at the line they opened.
- **Nesting limits** (`MAX_EXPRESSION_DEPTH`, `MAX_STATEMENT_DEPTH`, `MAX_CONDITIONAL_BRANCHES` in `src/parser/internal.h`): every stage recurses over the tree, so the parser rejects deeper input. Anything new that recurses (a new expression form, a new kind of body) must count toward these. Never recurse along a list (`node->next`, an `elf` chain); walk it with a loop. When a message names a token, use `token_registry_describe()` (`')'`, `'fun'`, `end of line`), never enum numbers or `display_name`. When it quotes a bit of source made of several words (`'elf say'`), build it from `token_registry_get_lexeme()`.

### Checker Pattern
- Report errors with `report_error(node->location.line, fmt, …)`.
- `check_expression()` returns `TYPE_ERROR` when an error was already reported for that expression; don't report a second one for it. `TYPE_ZIL` is a real type (a `zil` call's result) and is reported normally.
- Check an expression before declaring the name it initializes, and declare names even after a type error, so later uses don't cascade into "undefined" errors.
- `eat(TokenType)` consumes and advances (or reports and returns `false`). The global `token` holds the current lookahead.

### Adding a New Feature (checklist)
1. **Tokens** — Add to `TokenType` enum in `types.h`, add lexer rule in `src/lexer/lexer.l`, register in `src/language/token_registry.c`
2. **C syntax constants** — Add output strings to `src/codegen/c_syntax.h`
3. **AST** — Add `NodeType`, union member, `create_*_node()` in `ast.h`/`ast.c`, update `free_ast()`
4. **Parser** — Route from `parse_statement()` or the expression parser to the matching `src/parser/` file (syntax only)
5. **Checker** — Add a case in `check_statement()` or `expression_type()` that calls into the matching `src/checker/` file: resolve names, fill in types, report semantic errors
6. **Codegen** — Add a case in `generate()` (`src/codegen/codegen.c`) that calls into the matching `src/codegen/` file, use formatters/constants
7. **Tests** — Add `tests/run/<feature>/*.w` (+ `.out`) for what should work and `tests/errors/<feature>/*.w` for each new error, then `make test` and `make test-asan`
8. **Status** — Update `docs/LANGUAGE.md`

### Build
```
make clean && make                          # everything goes to build/ (gitignored); warnings are errors
./build/wlang examples/hello.w              # build and run
./build/wlang build examples/hello.w --emit-c out.c   # see the generated C (also writes ./hello)
./build/wlang check examples/hello.w        # errors only
```

### Tests
```
make test          # all tests: tests/unit/ (pure rules, e.g. every type × operator), tests/run.sh, tests/driver/test.sh
make test-asan     # same tests, wlang and the test programs built with AddressSanitizer + UBSan (ASAN_LEAKS=1 on Linux adds leak checks)
make analyze       # clang static analyzer over src/
make fuzz          # mutation fuzzer (tests/fuzz/fuzz.py) against the sanitizer build; FUZZ_RUNS=, FUZZ_SEED=
tests/run.sh loops # only tests whose path contains "loops" (a feature folder or a file name)
```
- CI (`.github/workflows/ci.yml`) runs all of these on every PR and push to `develop`: build and tests on Linux and macOS, `analyze` and `fuzz` on Linux, plus a long fuzz run nightly. A PR merges only when CI is green.
- A fuzz failure saves its input to `build/fuzz-failures/` (an artifact in CI). Turn it into a test in `tests/errors/` or `tests/run/` when fixing it.
- Tests are grouped by language feature, named after the sections of `docs/LANGUAGE.md` (`blocks`, `comments`, `types`, `variables`, `functions`, `operators`, `control_flow`, `loops`, …), not by compiler stage: every test runs the whole pipeline. Add a new folder when a new section gets its first test.
- Modules a test uses go in a `lib/` folder next to it (`tests/run/modules/lib/shapes.w`): the runner skips `lib/` folders.
- `tests/run/<feature>/NAME.w` must build with `wlang build` (C compiled with `-Wall -Wextra -Werror`) and print exactly `NAME.out`. Put `-- exit: N` at the top for a non-zero exit code.
- `tests/errors/<feature>/NAME.w` must fail `wlang check`. List every expected error as `-- error: line N: message`. Extra errors fail the test, so error cascades get caught.
- `tests/driver/test.sh` tests the `wlang` command itself (commands, options, exit codes, which files get written). Add a case there when the command line changes.
- Never generate a `.out` file without checking its contents by hand first. Prefer output lines like `label EXPECTED => ACTUAL` so the file shows its own correctness.
- `playground/` is the user's private scratch space (gitignored). Don't put tests there.
- `examples/` holds public, tracked example programs. Keep them working: transpile and run them after language changes.

## Working Process
- `ROADMAP.md` is the plan: steps, each split into one-PR tasks with "done" criteria. `DECISIONS.md` holds open syntax / design questions with proposals.
- **Before a step starts, its plan is approved by the user**, including any `DECISIONS.md` items it needs. Don't pick syntax or keywords on your own.
- Within an approved step, for each task:
  1. `git checkout develop && git pull`, then branch `money/<topic>`.
  2. Implement, add tests (they must fail without the change when they cover a bug), keep `docs/LANGUAGE.md` current. **When replacing how a feature works, first add tests that pin what it does today** (every case it handles, not just the new ones): the `log` rewrite lost `str + str` and escapes because only the new behaviour was tested.
  3. `make test`, `make test-asan`, `make analyze` locally; push and open a PR into `develop`.
  4. Run an independent review (fresh-eyes review skill), fix what's real.
  5. Merge only when every CI check is green: `gh pr merge <n> --merge --admin --delete-branch`. `--admin` is needed because the ruleset's one approving review can't be given on the user's own PRs, but it also skips required checks, so never run it while CI is red or pending. Then pull `develop` and check the task off in `ROADMAP.md`.
- Always ask first before: releases and tags, changes to the Homebrew tap (`moneyrudh/homebrew-w`), force-pushes, repository settings.
- Stop and report instead of pushing on when a task fails twice, CI is red for reasons outside the task, or a decision is needed.

## Language Status — `docs/LANGUAGE.md`
`docs/LANGUAGE.md` is the single source of truth for W Lang syntax and what is supported, partial, decided, or just an idea.
- **Read it before any language work.** Don't infer features from the code or from `grammar/` (older drafts).
- **Update it in the same change** whenever a feature is added, changed, removed, or found broken. Only mark ✅ after transpiling, compiling, and running a test program.
- Don't duplicate its tables here.
