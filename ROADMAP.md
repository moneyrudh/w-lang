# Roadmap

Where W is going and in what order. The long-term goal is **simple games written in W** (raylib through
W wrappers), then playing them in a browser.

How this file is used:
- Work happens one **step** at a time. Before a step starts, its plan (including any syntax choices from
  [`DECISIONS.md`](DECISIONS.md)) is approved; then it's built as one or more PRs, each reviewed, merged on
  green CI, and checked off here.
- Every task is small enough for one PR and says when it's **done**. "Done" always also means: tests
  added, `make test` / `make test-asan` / CI green, `docs/LANGUAGE.md` updated.
- [`docs/LANGUAGE.md`](docs/LANGUAGE.md) stays the source of truth for what works. This file is the plan.

Status: ✅ done · 🔨 in progress · ⏳ next · ⬜ later · ❓ blocked on a decision

---

## Step 1 — Automation ✅

- ✅ CI on every PR and push: build with `-Werror`, tests, sanitizers (leaks on Linux), static analyzer, fuzzer
- ✅ `ROADMAP.md`, `DECISIONS.md`, and the working process in `CLAUDE.md`

## Step 2 — Finish the core language ✅

1. ✅ **Parser error recovery.** Done: an unclosed `(` / `[` / `{` reports `'(' was never closed`
   where it opened when a statement or the end of the file follows (a line starting with a name is
   reported where it stops making sense); one mistake gives one error (`fun f(a: num b: num)`, `fun w() num`); `eat()` no
   longer exits the process.
2. ✅ **Nesting limit.** Done: deep nesting and long chains give one error instead of a segfault
   (150 expression levels, 100 statement levels, 1,000 branches per conditional, sized so the C compiles
   with clang); long statement lists and `elf` chains no longer overflow `free_ast()`; the fuzzer gains a deep-nesting mutation.
3. ✅ **`log` takes any expression.** Done: `log(x + 1)` prints `2` for `x = 1`, `log(f(), x > y)` work,
   `bool` prints `true` / `false` (D10), and one test covers every type × operator pair (D8, D9);
   pieces are separated by spaces as today.
4. ✅ **Unary minus.** Done: `-x`, `-3`, `-(a + b)`, `- -x` for `num` and `real`.
5. ✅ **`%` / `mod` modulo** for `num` (D1), with wrap-around arithmetic (D11) and division by zero
   stopping the program with its line.
6. ✅ **`str + str`.** Done: concatenation produces a new string (needs a small runtime: allocation and
   freeing rules, D2): the generated C frees it, W code never does.
7. ✅ **`dec x := 5`** type inference. Done: the type comes from the initializer; `:=` without a
   value is an error.
8. ✅ **Global variables** (`dec` at top level). Done: readable and assignable from every function;
   initializers must be constant.
9. ✅ **Per-path return checking.** Done: a `ret` inside only one branch of `say` no longer satisfies
   "must return a value".
10. ✅ **Number literal ranges.** Done: a `num` literal outside -2147483648..2147483647 or a `real`
   literal past the largest float is a type error (the checker's, so other type errors still show);
   `-2147483648` works and its C compiles with `-Werror`. Overflow at run time is D11.

11. ✅ **Traces** (D12). Done: a run-time error prints the W call chain (function and line of each
   call), like Python's traceback; the generated C keeps a small call stack; `wlang` compiles with
   `-O2` by default.
12. ✅ **Small fixes from reviews:** `fun w()` without a return type exits with 0; `w()` must return `num`
   or nothing and takes no parameters; unused parameters don't make the generated C warn.

## Step 3 — Data ✅

1. ✅ **Pods** (D3, D13). Declarations, values with field names, reading and assigning fields,
   passing and returning (copied), nested pods, globals, `log` printing a pod.
2. ✅ **`ref` parameters** (D13, D16). `fun bounce(b: ref Ball)`, called `bounce(ref b)`, changes
   the caller's variable (any type, `str` too); one use per statement for a variable passed with ref.
3. ✅ **`str` fields in pods.** A pod with a `str` field (here or in a pod inside it) is stored,
   copied and freed like a `str` (D2 extended to pods); LeakSanitizer covers it in CI. (The plan
   also named the flat-memory driver test, but it builds at `-O2`, where clang deletes a leaked
   copy nothing reads: with a free removed on purpose it stayed at 1.7 MB, 207 MB at `-O0`.)
4. ✅ **`vec`** (D4, D14, D15). `vec[T]` for any T, literals, indexing with a bounds check that
   stops the program with a trace, copy-on-write, `add` / `pop` / `add_front` / `pop_front` / `len`.
5. ✅ **`loop x in v`** (D5), with `loop i, x in v`.
6. ✅ **Modules** (D6): `use name`, `use folder.name`, qualified names.

## Step 4 — Games 🔨

1. ✅ **Calling C functions** (D7): `ext fun …` with values that mean the same in C, `ext lib`.
   C structs go through a C helper in 4.2.
2. ✅ **`raylib.w`** in the standard library (`stdlib/`), with a C helper for raylib's structs.
   A window opens and draws from a W program; `wlang` links raylib when a program uses it.
3. ✅ **Pong** in W: `examples/games/pong.w`.
4. ⬜ **Snake**, then **Breakout**.

## Step 5 — Showcase and editors 🔨

Approved 2026-11-28: a website on wlang.dev (on GitHub Pages, the user's choice on 2026-11-29), then a
language server in `wlang` itself, a VS Code extension, and a release that ships them.

1. ✅ **wlang.dev**: a static site in `site/` (landing page, get started, the tour), minimal and dark in
   JetBrains Mono. Every program on it is run by the driver tests. Published to GitHub Pages by
   `.github/workflows/pages.yml` when it changes on `develop`.
2. ✅ **`wlang lsp`**: a language server (stdio, JSON-RPC) in the same binary: errors as you type,
   hover (types), go-to-definition. `wlang ide-info` does the analysis.
3. ✅ **VS Code extension** (`editors/vscode`): syntax highlighting and the language server client; a `.vsix`.
4. ⬜ **Release 0.3.0**: Homebrew ships `wlang lsp`.

Later (💭): games compiled to WebAssembly and playable on the site; a WebAssembly backend for an
in-browser playground.

## Tooling, any time ⬜

- ⬜ Make `transpile()` re-entrant (no process-global state), then a libFuzzer target alongside the
  mutation fuzzer.
- ⬜ Fuzzer oracle: every program `wlang check` accepts must produce C that compiles.
- ⬜ Deeply indented input is slow: 3,000 nested blocks (an 18 MB file, far past the 100-level limit)
  take ~17 s to reject. Find the quadratic step.
- ⬜ `mangle_identifier()` uses a fixed 512-byte buffer: names over ~500 characters are truncated and
  two such names with the same start collide. Limit name length in the lexer, or emit names directly.
- ⬜ Release script: tag, GitHub release, bump the Homebrew formula (still asks before running).
