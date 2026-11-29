# W Lang — Language Reference & Status

This is the single source of truth for what W Lang **is**, what **works today**, and what is **decided but not built yet**.

**Rule:** every change that adds, removes, or changes a language feature updates this file in the same commit. Status reflects what was *verified by running it*, not what the code looks like it should do. A ✅ should be covered by a test in `tests/` (`make test`).

Legend: ✅ works end-to-end (transpiles, compiles with the C compiler, runs correctly) · 🚧 partial / buggy · 📐 decided, not built · 💭 idea, not decided

---

## 1. Program structure

| Feature | Status | Notes |
|---|---|---|
| Entry point `fun w(): num` → C `main()` | ✅ | Return value becomes the process exit code. `fun w()` with no return type exits with 0. `w()` takes no parameters, and returns `num` or nothing |
| Functions in any order | ✅ | The checker collects every signature before checking bodies, so calls may come before definitions (including mutual recursion) |
| Name mangling (`x` → `W__x_v`, `f` → `W__f_f`) | ✅ | Lets W names like `main` coexist with C |
| Global variables (`dec` at top level) | ✅ | Visible in every function, wherever they're declared in the file; any function can assign them. The value must be a constant (literals and operators; no variables, calls or text operations, and no integer division by zero), because it's set before any function runs. `dec g := 5` works too. A local may shadow a global |
| `use` modules | ✅ | See §1a |
| Macros, namespaces | 💭 | Listed as top-level constructs in early drafts |

## 1a. Modules

```
-- lib/shapes.w
pod Circle
    r: real

fun area(c: Circle): real
    ret 3.14 * c.r * c.r

-- main.w
use lib.shapes

fun w(): num
    dec c := shapes.Circle(r: 2)
    log(shapes.area(c))
    ret 0
```

| Feature | Status | Notes |
|---|---|---|
| `use name`, `use folder.name` | ✅ | D6. Loads `name.w` / `folder/name.w` from the using file's folder (subfolders only). `use` lines go first in a file. Each file is loaded once, so modules may use each other. A missing file is an error (no standard library yet) |
| Qualified names: `shapes.area(c)`, `shapes.Circle(r: 2)`, `dec c: shapes.Circle`, `config.speed = 3` | ✅ | Everything a module defines (functions, pods, globals) is used by the last part of its name. Its globals can be read, assigned and passed with `ref` |
| Inside a module | ✅ | Its own names are plain (`area`, `Circle`); it sees only what it defines and what it uses itself, never the main file's names. Its `w()` is an ordinary function (`a.w()`): only the main file's `w()` starts the program |
| Errors in a module's file | ✅ | Name the file: `Error in lib/shapes.w on line 3: ...`; messages write a module's names as files do (`util.nope`, not `lib.util.nope`). A run-time error's trace names a module function's file: `in util.share (lib/util.w), line 9` |
| Errors | ✅ | A missing module, the main file using itself, `use` after other declarations, the same `use` twice, two used modules with the same last name, a variable, parameter or loop name named like a used module |
| `use math.sqrt` (a name brought in directly), privacy | 💭 | |

## 1b. The standard library

`use name` looks for `name.w` next to the file using it, then in the standard library, which ships with
`wlang` (`share/wlang/lib` next to the binary when installed, `stdlib/` in the repo; `$WLANG_STDLIB`
overrides it). A file next to the program's files wins over a standard module of the same name, and
the two stay separate modules. A standard module's own `use` lines look only in the standard library,
so a program's files can't replace what it uses. A standard module can come with a C file of the same
name, compiled in one file with the program's C, so C checks it against its `ext fun`s. Errors in a
standard module name its real path.

**`raylib`** (✅, needs raylib: `brew install raylib`): a window, drawing, keys and time.

```
use raylib

fun w()
    raylib.open(800, 450, "hello")
    loop while raylib.is_open()
        raylib.begin_frame()
        raylib.clear(raylib.black)
        raylib.rect(20, 60, 100, 40, raylib.red)
        raylib.text("hello from w", 20, 20, 30, raylib.white)
        raylib.end_frame()
    raylib.close()
```

| What | Notes |
|---|---|
| `open(width, height, title)`, `is_open()`, `close()`, `width()`, `height()` | The window; `open` runs at 60 frames a second |
| `begin_frame()`, `end_frame()`, `frame_time()` | A frame's drawing goes between the two; `frame_time()` is the seconds since the last one (a `real`) |
| `clear(c)`, `rect(x, y, w, h, c)`, `circle(x, y, r, c)`, `line(x1, y1, x2, y2, thickness, c)` | `real` positions in pixels from the top left |
| `text(t, x, y, size, c)`, `number(n, x, y, size, c)`, `text_width(t, size)` | `num` positions; `number` draws a `num` (a score) |
| `is_down(key)`, `was_pressed(key)` | `key_up`, `key_down`, `key_left`, `key_right`, `key_space`, `key_enter`, `key_escape`, `key_w`, `key_a`, `key_s`, `key_d`, `key_p`, `key_r` |
| `random(low, high)` | A whole number from low to high, both included |
| `Color(r:, g:, b:, a:)` | 0–255 each; `white`, `black`, `gray`, `dark_gray`, `red`, `orange`, `yellow`, `green`, `blue`, `purple` |

## 2. Block syntax

| Feature | Status | Notes |
|---|---|---|
| Indentation-based blocks (Python style) | ✅ | Spaces only; tabs, an indented first line, and dedents that match no outer block are errors |
| Newline ends a statement | ✅ | Newlines inside `( )` `[ ]` `{ }` are ignored, so expressions can span lines. Blank and comment-only lines are ignored |
| `,` ends a condition — enables one-liners | ✅ | `say x is 5, stop`. Optional before an indented block. After `else` / `loop forever` (no condition) the comma is optional: `else stop` |
| Parens around conditions optional | ✅ | `(cond)` is just a grouped expression |
| `;` | ✗ removed | Error: "W doesn't use ';'" |
| `{ }` blocks | ✗ removed | `{ }` reserved for future map literals |
| `.` as statement terminator | ✗ rejected | Conflicts with member access, ranges, floats |
| Empty block placeholder (like Python's `pass`) | 💭 | A block currently needs at least one statement |

Example:
```
fun w(): num
    dec x: num = 0
    loop while x < 10
        x = x + 1
        say x is 3, skip
        say x is 9, stop
    ret x
```

## 3. Comments

| Syntax | Status | Meaning |
|---|---|---|
| `-- text` | ✅ | Single-line throwaway comment (also after code) |
| `--- … ---` | ✅ | Multi-line throwaway comment; unclosed is an error |
| `note text` | ✅ | Doc comment; stack consecutive `note` lines for multi-line docs |
| Doc comments carried into the C output | 💭 | Currently discarded like throwaway comments |

Gotcha: `x--1` is `x` followed by a comment.

## 4. Types

| W Lang | C | Status | Notes |
|---|---|---|---|
| `num` | `int` | ✅ | -2147483648 to 2147483647. A literal outside that is an error (`-2147483648` itself works: a `-` written before a number is part of it). Arithmetic wraps around on overflow (`2147483647 + 1` is `-2147483648`), as in Java and Go (D11). Dividing by zero stops the program: `W error on line N: division by zero` (`modulo by zero` for `%`) |
| `real` | `float` | ✅ | Up to about 3.4e38; a larger literal is an error |
| `chr` | `char` | ✅ | Escapes `\n \t \\ \' \"` |
| `str` | `char*` | ✅ | Literals, variables, comparison, `a + b` anywhere. Escapes `\n \t \\ \' \"` (an unknown one like `\q` is kept as written). Memory is handled for you: each variable owns its own copy of its text, which is freed when it's replaced or its block ends; joined text in the middle of an expression is freed after the statement. Memory stays flat in loops |
| `bool` | `bool` | ✅ | `true` / `false`, printed by `log` as `true` / `false`. No arithmetic on `bool` (D9): `true + 1` is an error |
| `zil` | `void` | ✅ | Function return type only: a `zil` variable or parameter is an error, and so is using a `zil` call's result as a value |
| `vec[T]` | pointer to a shared block | ✅ | See §4b |
| `map set heap stack que link tree` | — | 💭 | Reserved words |
| `pod` | struct | ✅ | See §4a |

Collection ideas from early drafts (💭): data structures ship with the transpiler and are pulled in with `use`; `map` uses a random hash seed per run; `que` may get a priority option; `link[Node]` / `tree[Node]` take a `pod`. Literal syntax drafts:
```
dec m: map(num, str) = {2: "two", 3: "three"}
dec q: que(str) = ["one", "two", "three"]
```

Implicit conversions (assignment, arguments, `ret`): `num ↔ chr`, `num ↔ bool`, `num/chr/bool → real`. `str` converts to nothing.

Operators by type (every combination is checked by `tests/unit/type_rules.c`): `+ - * /` take `num`, `real`, `chr` (`'a' + 1` is `98`; any `real` makes the result `real`), and `+` also joins two `str`s; `str` with anything else and any `bool` are errors (D8, D9). Comparisons take any two non-`str` values, or two `str`s. `and` / `or` take anything but `str`. Unary `-x` takes `num`, `real` and `chr` (`-'a'` is a `num`, so `dec c: chr = -'a'` is an error); `not x` takes anything but `str`. Nothing takes `zil`.

## 4a. Pods

```
pod Vec
    x: real
    y: real

pod Ball
    pos: Vec
    speed: real

fun w(): num
    dec b := Ball(pos: Vec(x: 1, y: 2), speed: 3)
    b.pos.x = b.pos.x + b.speed
    log(b)                  -- Ball(pos: Vec(x: 4.000000, y: 2.000000), speed: 3.000000)
    ret 0
```

| Feature | Status | Notes |
|---|---|---|
| `pod Name` with `field: type` lines | ✅ | Top level only (inside a function it's an error); at least one field. Fields are `num real chr bool str` or another pod. A pod can't contain itself |
| Values: `Ball(pos: ..., speed: 3)` | ✅ | Every value names its field; left-out fields are zero; a value converts like an assignment (`num` → `real`) |
| `b.x`, `b.pos.x`, `make().x` | ✅ | Reading fields of variables, calls and values |
| `b.x = value` | ✅ | Assigning a field (of a field ...) of a variable |
| Pods are values (D13) | ✅ | Assigning or passing a pod copies it, its text too (D2): changing the copy never changes the original. `dec b: Ball` with no value is all zero, with `""` for its `str` fields (also for `str` fields a value leaves out) |
| `log(pod)` | ✅ | Prints `Name(field: value, ...)` |
| Operators on pods | ✅ | An error: use the fields. A pod can't be a condition either |
| `ref` parameters | ✅ | A function changes the caller's pod through one (§6) |

## 4b. Vecs

```
fun w(): num
    dec v := [1, 2, 3]
    v.add(4)                 -- [1, 2, 3, 4]
    v.add_front(0)           -- [0, 1, 2, 3, 4]
    v[1] = 10
    dec last := v.pop()      -- 4
    dec first := v.pop_front()   -- 0
    log(v, v.len)            -- [10, 2, 3] 3
    ret 0
```

| Feature | Status | Notes |
|---|---|---|
| `vec[T]` for any `T` | ✅ | `vec[num]`, `vec[str]`, `vec[Ball]`, `vec[vec[num]]` (vecs nest up to 32 deep in a type). A pod can hold a `vec` of itself |
| Values `[a, b, c]`, `[]` | ✅ | The item type comes from where the value goes (`dec v: vec[real] = [1, 2]`, `v = []`, an argument, a field, `ret`); otherwise from the items, which must have one type (`num` items join `real` ones). `[]` needs a place that says its type. `dec v: vec[num]` with no value is empty |
| `v[i]`, `v[i] = x`, `v[i].field = x` | ✅ | `i` is a `num`. An index outside the vec (or negative) stops the program with a trace: `index 3 is outside the vec (length 3)` |
| `v.len` | ✅ | |
| `v.add(x)`, `v.add_front(x)`, `v.pop()`, `v.pop_front()` | ✅ | D15. A ring buffer: both ends and `v[i]` are constant time. `pop` on an empty vec stops the program with a trace. They change the vec, so it must be a variable (or a field or item of one); like `ref` (D16), the vec can't also be used elsewhere in the same statement (`log(v.pop(), v.len)` is an error) |
| Copy-on-write (D14) | ✅ | Assigning or passing a vec shares it, so it's as cheap as a pointer; the first change to a shared vec copies it. A copy never sees a change: `dec b := a`, then `b[0] = 9` leaves `a` as it was. `ref vec[T]` parameters change the caller's vec |
| Memory | ✅ | Freed automatically, like `str` (D2): a vec frees its items when its last copy goes |
| `log(v)` | ✅ | `[1, 2, 3]`; items print as `log` prints them |
| Operators on vecs, a vec as a condition | ✅ | Errors: use the items / `v.len > 0` |
| `ref v[i]` | ✅ | An error: pass the vec |
| Looping over a vec | ✅ | `loop x in v`, `loop i, x in v` (§10) |

## 5. Variables

| Feature | Status | Notes |
|---|---|---|
| `dec x: num = 5` | ✅ | |
| `dec x: num` (default value) | ✅ | `num` 0, `real` 0.0, `chr` `'\0'`, `bool` false, `str` empty text (never null) |
| Assignment `x = expr` | ✅ | Type-checked |
| `dec x := 5` (type inference) | ✅ | The variable takes the value's type, and keeps it (`dec r := 2.5` is a `real`; assigning a `str` to it later is an error). Needs a value; a `zil` call has no type to take. Function signatures always spell out their types, so inference stays local |
| `x: num = 5` (without `dec`) | 🚧 | Old notes claim it works; it does not |
| `+=`, `++` | 💭 | In early spec drafts only |
| Block scoping | ✅ | Every block and one-line body is a scope. Inner blocks may shadow outer names, and the new variable's value can use the outer one (`dec n := n + 1`); redeclaring in the same scope is an error. Parameters share the function body's scope (as in C) |

## 6. Functions

| Feature | Status | Notes |
|---|---|---|
| `fun name(a: num, b: real): num` | ✅ | |
| Omitted return type means `zil` | ✅ | |
| `ret` / `ret expr` | ✅ | Return type checked against the declaration |
| Missing `ret` in non-`zil` function is an error | ✅ | Checked per path: every way through the body must end in `ret`. A `say` chain counts when it has an `else` and every branch returns; a `loop forever` (or `loop while true` / `loop until false`) counts when no `stop` leaves it, and the body still needs a `ret` somewhere; other `loop while` / `until`, and `loop x in v`, may run zero times, so they don't |
| Calls as expressions and statements | ✅ | |
| Argument count and types checked against the signature | ✅ | Arguments convert like assignments (e.g. `num` → `real`) |
| `ref` parameters: `fun bounce(b: ref Ball)`, called `bounce(ref b)` | ✅ | D13, D16. The function changes the caller's variable (any type, `str` too). The call must say `ref`; it takes a variable or a field of one (`ref b.pos`), of exactly the parameter's type. A variable passed with `ref` can't be used elsewhere in the same statement (non-overlapping fields can). `ref` goes only before a parameter's type. Inside the function, a ref can be a global under another name (`f(ref g)`): a `str` ref (or a ref to a pod with text, for its text) is read through a copy, like a global, so that's safe; for other types, `log(a, bump_g())` may print `a` before or after the call changes it, as `log(g, bump_g())` already does |

## 6a. Calling C

```
ext lib "m"
ext fun sqrtf(x: real): real

fun w(): num
    log(sqrtf(9))            -- 3.000000
    ret 0
```

| Feature | Status | Notes |
|---|---|---|
| `ext fun Name(params): type` | ✅ | D7. A C function by its C name, with no body; called like any function (from a module, qualified: `cmath.sqrtf(4)`). Parameters are `num` (C `int`), `real` (`float`), `bool` or `str` (`const char*`: C may only read it during the call). It returns `num`, `real`, `bool` or nothing. No `ref`, pods, vecs or `str` results yet. `w()` can't be one, nor can a C keyword, `main` or a `W__` name; two declarations of one C function must agree. A C function isn't in traces. The declaration must match C's: `real` is C's `float`, so libm's `sqrt` (a `double`) is `sqrtf` here. A mismatch with a function C knows is an error (a program with ext funs is compiled with `-Werror`). `ext` is a reserved word |
| `ext lib "name"` | ✅ | Links the library: its flags come from `pkg-config` when it knows it (Homebrew's libraries are outside the default paths), else `-lname`. Letters, digits and `_ . + -` only |

## 7. Operators

| Operators | Status | Notes |
|---|---|---|
| `+ - * /` | ✅ | Grouping with `( )` preserved |
| `==` `eq` `is` · `!=` `ne` `is not` | ✅ | `is !x` means `== (!x)` |
| `<` `lt` · `>` `gt` · `<=` `le` · `>=` `ge` | ✅ | `str` vs `str` emits `strcmp` |
| `and` `&&` · `or` `\|\|` · `not` `!` | ✅ | `not` binds tightly like C's `!` |
| Unary minus `-x` | ✅ | `-3`, `-x`, `-(a + b)`, `x - -3`. On `num`, `real` and `chr` (`-'a'` is `-97`); `-true` is an error (D9). Two minus signs need a space, `- -x`: `--` starts a comment |
| `%` / `mod` | ✅ | Remainder of whole-number division (`num`, `chr`; not `real`). Same precedence as `*` and `/`. The sign follows the left side, as in C: `-17 % 5` is `-2` |
| Ternary `cond ? a : b` | 💭 | Early drafts; may get a W-style spelling instead |

Precedence, lowest to highest: `or` → `and` → equality → comparison → `+ -` → `* / %` → unary.

## 8. Output

| Feature | Status | Notes |
|---|---|---|
| `log(a, b, …)` | ✅ | Each argument is any expression (`x + 1`, `f(x)`, `x > y`), printed separated by spaces, then a newline. `log()` prints an empty line |
| How values print | ✅ | `num` `42`, `real` `2.500000`, `chr` `w`, `str` as is (a `%` in text is safe), `bool` `true` / `false` |
| `log(nothing())` | ✅ | Error: a `zil` call has no value to print |
| `log("Hello, " + name)` | ✅ | `str + str` inside `log` prints the pieces side by side (no space) |
| `log("a" + x)` | ✅ | Error when `x` isn't a `str` (D8): mix text and values with commas, `log("a", x)` |

## 9. Control flow

| W Lang | C | Status |
|---|---|---|
| `say cond` / `when cond` | `if (cond)` | ✅ |
| `lest cond` | `if (!(cond))` | ✅ |
| `elf cond` | `else if (cond)` | ✅ |
| `elf lest cond` / `nor cond` | `else if (!(cond))` | ✅ |
| `else` | `else` | ✅ |

Errors (all ✅): `elf say`, `elf when`, `elf nor` (with the fix in the message); `elf`/`nor`/`else` without a preceding `say`/`when`/`lest`; a `str` condition; a call to a `zil` function as a condition.

```
say x > 10 and not is_error
    log("big and safe")
elf lest is_blocked
    log("not blocked")
nor logged_out, log("not logged out")
else
    log("fallback")
```

## 10. Loops

| W Lang | C | Status |
|---|---|---|
| `loop while cond` | `while (cond)` | ✅ |
| `loop until cond` | `while (!(cond))` | ✅ |
| `loop forever` | `while (true)` | ✅ |
| `skip` | `continue` | ✅ |
| `stop` | `break` (innermost loop) | ✅ |
| `loop x in v`, `loop i, x in v` | `while` over a copy of `v` | ✅ D5. `v` is a vec; the loop goes over `v` as it was when the loop started, so changing `v` in the body doesn't change what it visits. `x` is a copy of each item (change `v[i]` to change the vec); `i` is its index (a `num`). Both exist only inside the loop and hide outer names there; the body shares their scope, so a `dec` in it can't reuse them (as with a function's parameters). `skip` / `stop` / `ret` work as in any loop. One line: `loop x in v, total = total + x`. `in` is a reserved word |
| `loop i in 0..10`, `loop k, v in m` | — | 💭 |
| `exit` (end program) | — | 💭 |

Errors (all ✅): `loop` without `while`/`until`/`forever`/a name; `skip` / `stop` outside a loop; `loop x in` something that isn't a vec; the same name for the index and the item.

```
loop while i < 10
    i = i + 1
    say i is 3, skip
    say i is 8, stop
loop until n >= 5, n = n + 1
```

## 11. Tooling

| Feature | Status | Notes |
|---|---|---|
| `wlang lsp` | ✅ | A language server (LSP, over stdin / stdout) for editors: errors as you type, hover (a name's type, a function's signature, a pod's fields), go to definition (into modules and the standard library). Every change is analyzed by `wlang ide-info` in a fresh process. The VS Code extension (`editors/vscode`, a `.vsix` with each release) starts it, and adds syntax colours |
| `wlang ide-info file.w` (text on stdin) | ✅ | For editors (the language server runs it): the file's errors, and the names in its expressions and declarations with their types and where they're declared, as JSON (its shape is described at the top of `src/driver/ide.c`). Unsaved text counts; a module's file can be checked on its own (it needs no `w()`, and may call its own). Type names in annotations and `use` lines aren't covered yet |
| `wlang` CLI | ✅ | See below. Exits 1 on any W error and writes nothing; 2 on a bad command line. Syntax errors are reported first; type errors only once there are none, so one typo doesn't cascade. Each broken statement gives one syntax error and parsing continues on the next line, so several mistakes are reported in one run. An unclosed bracket is reported on the line where it opened when the next line starts a statement (`dec`, `ret`, `say`, `loop`, …) or the file ends |
| Run-time errors and traces | ✅ | A run-time error (division or modulo by zero) stops the program and prints the chain of W calls that led to it, innermost first (`in average, line 4` / `called from update, line 7` / …). Up to 20 calls are all shown; a longer chain shows its 10 innermost and 5 outermost. Always on (D12) |
| Optimization | ✅ | `wlang` compiles the generated C with `-O2`: programs run faster, compiling takes longer (noticeable only for very large functions, e.g. ~1.7 s for 2,000 statements). The C is written so the optimizer can't change what a program does |
| Nesting limits | ✅ | Expressions: 150 levels, counting the expression itself, each `(`, `not` and call inside it, and each operator in a chain (so at most 149 nested parentheses). Statements: 100 levels counting the function body (so 99 nested blocks inside a function). A conditional: 1,000 branches. Pods: 100 levels of pods inside pods. Past any of them, one error instead of a crash; together they keep the generated C within what clang accepts (256 nested brackets, a long `else if` chain, deeply nested structs) |
| Program arguments | 🚧 | Passed to the program, but W can't read them yet (💭) |

```
wlang hello.w [args…]           build to a temp dir and run; exit code = w()'s return value
wlang run hello.w [args…]       same (bare form is shorthand)
wlang build hello.w             native binary → ./hello
      -o <name>                 output name
      --emit-c [path.c]         also keep the generated C (default: <output>.c)
      --cc <compiler>           C compiler (default: $CC, else cc)
wlang check hello.w             type-check only; no C compiler needed
wlang --version | --help
```
Arguments after the `.w` file are passed to the program, so `run`'s options go before the file (reading arguments from W is 💭).

| Feature | Status | Notes |
|---|---|---|
| `make install` / `make uninstall` | ✅ | `$(PREFIX)/bin/wlang`, `PREFIX` defaults to `/usr/local`; `DESTDIR` supported |
| `brew install moneyrudh/w/wlang` (tap repo `moneyrudh/homebrew-w`) | ✅ | Since v0.1.0. `brew tap moneyrudh/w` then `brew install wlang` also works. A new version is a tagged release plus a `url` / `sha256` bump in `Formula/wlang.rb` |
| homebrew-core (`brew install wlang` with no tap) | 💭 | Needs notability first (stars / forks / watchers) |
| Modules (a program across several `.w` files, `use` to import) | 📐 | Needed before the two rows below |
| Standard library | 📐 | Written in W, ships with `wlang` (installed to `$(PREFIX)/lib/wlang/`, found relative to the binary), pulled in with `use`. Only used modules end up in the generated C |
| `wlang install <git url>` | 📐 | Third-party packages are git repos (Go-style, no registry). `wlang` runs `git`, caches per version under `~/.wlang/pkg/`, records exact versions in a project manifest; `wlang install` with no arguments fetches them all. Not Homebrew: brew only installs `wlang` itself |

## 12. Known bugs

- An unclosed bracket followed by a line that starts with a name or a value (`x = 3`, `f()`) is reported on that line (`Expected ')', got name`), not where it opened: such a line could be continuing the expression
