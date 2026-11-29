#!/usr/bin/env bash
# Tests of the wlang command itself: commands, options, exit codes, and which files
# each command writes. The language is tested by tests/run.sh.
#
# Every case runs in its own empty directory, so stray output files are caught.
#
# Usage: tests/driver/test.sh
# Env:   WLANG=path   (default ./build/wlang)

set -u

cd "$(dirname "$0")/../.." || exit 1
ROOT="$PWD"

WLANG="${WLANG:-./build/wlang}"
case "$WLANG" in /*) ;; *) WLANG="$ROOT/$WLANG" ;; esac

GOOD="$ROOT/tests/driver/exits_7.w"      # prints a line, exits 7
BROKEN="$ROOT/tests/driver/broken.w"     # one type error

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

if [ ! -x "$WLANG" ]; then
    echo "wlang not found at $WLANG (run make first)"
    exit 1
fi

pass=0
fail=0
failures=()

# ==================== helpers ====================

# starts a case in a fresh, empty directory
begin() {
    NAME="$1"
    CASE="$WORK/case$((pass + fail))"
    mkdir -p "$CASE" "$CASE.tmp"
    cd "$CASE" || exit 1
    : >"$WORK/reason"
}

# runs wlang with $TMPDIR pointed at a directory we can check afterwards
wl() {
    TMPDIR="$CASE.tmp" "$WLANG" "$@" >"$WORK/stdout" 2>"$WORK/stderr"
    STATUS=$?
}

problem() { echo "$1" >>"$WORK/reason"; }

expect_status() { [ "$STATUS" = "$1" ] || problem "exit code $STATUS, expected $1"; }
expect_stdout() { grep -qF -- "$1" "$WORK/stdout" || problem "stdout lacks: $1"; }
expect_stderr() { grep -qF -- "$1" "$WORK/stderr" || problem "stderr lacks: $1"; }
expect_file()   { [ -f "$1" ] || problem "missing file: $1"; }

# the case directory holds exactly these files (none when called without arguments)
expect_files() {
    local actual expected
    actual="$(cd "$CASE" && find . -type f | sed 's|^\./||' | sort | tr '\n' ' ')"
    expected="$(printf '%s\n' "$@" | sed '/^$/d' | sort | tr '\n' ' ')"
    [ "$actual" = "$expected" ] || problem "files written: [${actual% }], expected [${expected% }]"
}

# run and build must clean up their temporary directory
expect_temp_cleaned() {
    [ -z "$(ls -A "$CASE.tmp")" ] || problem "left behind in TMPDIR: $(ls -A "$CASE.tmp" | tr '\n' ' ')"
}

finish() {
    cd "$ROOT" || exit 1
    if [ -s "$WORK/reason" ]; then
        fail=$((fail + 1))
        failures+=("$NAME")
        echo "FAIL  driver: $NAME"
        sed 's/^/      /' "$WORK/reason"
        { echo "stdout:"; sed 's/^/  /' "$WORK/stdout"; echo "stderr:"; sed 's/^/  /' "$WORK/stderr"; } | sed 's/^/      /'
    else
        pass=$((pass + 1))
        echo "ok    driver: $NAME"
    fi
}

# ==================== run ====================

begin "bare file runs it"
wl "$GOOD"
expect_status 7; expect_stdout "hello from exits_7"; expect_files; expect_temp_cleaned
finish

begin "run passes on the exit code"
wl run "$GOOD"
expect_status 7; expect_stdout "hello from exits_7"; expect_files; expect_temp_cleaned
finish

begin "run accepts program arguments"
wl run "$GOOD" one two --three
expect_status 7; expect_files; expect_temp_cleaned
finish

begin "run with errors"
wl run "$BROKEN"
expect_status 1; expect_stderr "Error on line 3: Type mismatch"; expect_files; expect_temp_cleaned
finish

# ==================== build ====================

begin "build writes ./<name>"
wl build "$GOOD"
expect_status 0; expect_files exits_7; expect_temp_cleaned
"$CASE/exits_7" >/dev/null; [ $? = 7 ] || problem "built program didn't exit 7"
finish

begin "build -o"
wl build "$GOOD" -o hi
expect_status 0; expect_files hi; expect_temp_cleaned
finish

begin "build --emit-c keeps the C next to the executable"
wl build "$GOOD" -o hi --emit-c
expect_status 0; expect_files hi hi.c; expect_temp_cleaned
grep -q "int main" hi.c 2>/dev/null || problem "hi.c has no main()"
finish

begin "build --emit-c with a path"
wl build --emit-c out.c "$GOOD"
expect_status 0; expect_files exits_7 out.c
finish

begin "build with errors writes nothing"
wl build "$BROKEN" --emit-c
expect_status 1; expect_stderr "Error on line 3"; expect_files; expect_temp_cleaned
finish

# ==================== check ====================

begin "check a valid program"
wl check "$GOOD"
expect_status 0; expect_files
[ -s "$WORK/stdout" ] && problem "check printed to stdout"
finish

begin "check reports errors"
wl check "$BROKEN"
expect_status 1; expect_stderr "Error on line 3: Type mismatch"; expect_files
finish

# ==================== C compiler ====================

begin "run: options after the file belong to the program"
wl run "$GOOD" --cc no-such-cc-wlang
expect_status 7
finish

begin "missing --cc compiler"
wl run --cc no-such-cc-wlang "$GOOD"
expect_status 1; expect_stderr "C compiler 'no-such-cc-wlang' not found"; expect_temp_cleaned
finish

begin "CC from the environment"
CC=no-such-cc-wlang wl build "$GOOD"
expect_status 1; expect_stderr "C compiler 'no-such-cc-wlang' not found"; expect_files
finish

# ==================== command line ====================

begin "no arguments"
wl
expect_status 2; expect_stderr "Usage:"
finish

begin "unknown command"
wl compile "$GOOD"
expect_status 2; expect_stderr "unknown command 'compile'"
finish

begin "not a .w file"
wl build notes.txt
expect_status 2; expect_stderr "expected a .w file, got 'notes.txt'"
finish

begin "no file"
wl build -o hi
expect_status 2; expect_stderr "no .w file given"
finish

begin "-o only with build"
wl run -o hi "$GOOD"
expect_status 2; expect_stderr "-o only works with 'build'"
finish

begin "unknown option"
wl build --fast "$GOOD"
expect_status 2; expect_stderr "unknown option '--fast'"
finish

begin "missing file"
wl check nowhere.w
expect_status 1; expect_stderr "can't open 'nowhere.w'"
finish

begin "--version"
wl --version
expect_status 0; expect_stdout "wlang 0."
finish

begin "--help"
wl --help
expect_status 0; expect_stdout "Usage:"
finish

# ==================== big inputs ====================

begin "a function with 400,000 statements"
python3 -c "print('fun w(): num\n    dec x: num = 0\n' + '    x = x + 1\n' * 400000 + '    ret 0')" > long.w
wl build long.w -o long --cc true
expect_status 0
rm -f long.w long
finish

# ==================== strings don't pile up ====================

# 200,000 loop iterations, each making ~5 KB of strings (a declaration, an assignment, a
# condition), then 200,000 more leaving through stop and skip with temporaries in flight:
# about 1 GB if any of it lived past its statement or variable, a few MB if not
begin "string memory stays flat in a loop"
python3 - > flat.w <<'PY'
base = "y" * 1000
print(f"""pod P
    a: num

fun stopper(base: str)
    -- stop leaves temporaries from its condition
    loop forever
        say base + "z" is base + "z", stop

fun w(): num
    dec base := "{base}"
    dec s: str
    dec i := 0
    loop while i < 200000
        dec joined := base + base
        s = joined + "x"
        say base + "z" is "never", log("never")
        i = i + 1
    -- a log with a pod works out each value first, so the join is a temporary there (in a
    -- loop of its own: another statement's string temporaries would free it too)
    i = 0
    loop while i < 200000
        log(P(), base + base)
        i = i + 1
    i = 0
    loop while i < 200000
        i = i + 1
        stopper(base)
        -- skip leaves temporaries from its condition
        say base + "q" is base + "q", skip
    log("done")
    ret 0""")
PY
wl build flat.w -o flat
expect_status 0
peak_mb=$(python3 - "$CASE/flat" <<'PY'
import resource, subprocess, sys
subprocess.run([sys.argv[1]], stdout=subprocess.DEVNULL, check=True)
peak = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
print(peak // (1024 * 1024) if sys.platform == "darwin" else peak // 1024)   # bytes on macOS, KB on Linux
PY
)
[ "${peak_mb:-999}" -lt 50 ] || problem "peak memory ${peak_mb} MB, expected under 50 MB"
rm -f flat.w flat
finish

# ==================== checking stays fast ====================

# 100 pods in a chain (the deepest allowed), each with 3 fields of the next: a check that walks
# every path through them (instead of every pod) would take forever
begin "checking many nested pods is fast"
python3 - > chain.w <<'PY'
n = 100
for i in range(n):
    print(f"pod P{i}")
    for f in "abc":
        print(f"    {f}: P{i + 1}" if i + 1 < n else f"    {f}: num")
    print()
print("fun w(): num\n    ret 0")
PY
verdict=$(python3 - "$WLANG" "$CASE/chain.w" <<'PY'
import subprocess, sys
try:
    r = subprocess.run([sys.argv[1], "check", sys.argv[2]], capture_output=True, timeout=10)
    print(f"exit {r.returncode}")
except subprocess.TimeoutExpired:
    print("took over 10 s")
PY
)
[ "$verdict" = "exit 0" ] || problem "wlang check: $verdict"
rm -f chain.w
finish

# ==================== vecs stay fast ====================

# changing every item of a ref or global vec: each change must not copy the whole vec (which
# made this loop take seconds: reading an item went through a copy that left the vec shared)
begin "changing a ref or global vec's items is linear"
cat > fast.w <<'W'
dec g: vec[num]

fun bump_all(v: ref vec[num])
    dec i := 0
    loop while i < v.len
        v[i] = v[i] + 1
        i = i + 1

fun bump_global()
    dec i := 0
    loop while i < g.len
        g[i] = g[i] + 1
        i = i + 1

fun shout_all(v: ref vec[str])
    dec i := 0
    loop while i < v.len
        v[i] = v[i] + "!"
        i = i + 1

fun w(): num
    dec v: vec[num]
    dec words: vec[str]
    dec i := 0
    loop while i < 100000
        v.add(i)
        g.add(i)
        words.add("w")
        i = i + 1
    bump_all(ref v)
    bump_global()
    shout_all(ref words)
    log(v[99999], g[0], words[5])
    ret 0
W
wl build fast.w -o fast
expect_status 0
verdict=$(python3 - "$CASE/fast" <<'PY'
import subprocess, sys
try:
    r = subprocess.run([sys.argv[1]], capture_output=True, text=True, timeout=3)
    print(r.stdout.strip())
except subprocess.TimeoutExpired:
    print("took over 3 s")
PY
)
[ "$verdict" = "100000 1 w!" ] || problem "the program printed: $verdict"
rm -f fast.w fast
finish

# ==================== ext: calling C ====================

# a --cc that logs its arguments, then compiles
make_logging_cc() {
    printf '#!/bin/sh\necho "$@" >> "%s/cc.log"\nexec %s "$@"\n' "$CASE" "${CC:-cc}" > logging-cc
    chmod +x logging-cc
}

begin "ext lib: libraries linked once each, in the order written, -lname when pkg-config doesn't know one"
make_logging_cc
mkdir lib
printf 'ext lib "pthread"\next lib "m"\n\next fun sqrtf(x: real): real\n' > lib/helper.w
printf 'use lib.helper\n\next lib "m"\next lib "pthread"\n\nfun w(): num\n    log(helper.sqrtf(16))\n    ret 0\n' > prog.w
wl build prog.w -o prog --cc "$CASE/logging-cc"
expect_status 0
line=$(tail -1 cc.log)
case "$line" in *"-lm -lpthread"*) ;; *) problem "libraries not linked in order, once each: $line" ;; esac
[ "$(echo "$line" | grep -o -- '-lm' | wc -l | tr -d ' ')" = 1 ] || problem "-lm more than once: $line"
case "$line" in *"-Werror"*) ;; *) problem "no -Werror with ext funs: $line" ;; esac
[ "$(./prog)" = "4.000000" ] || problem "the program printed $(./prog)"
rm -rf lib prog.w prog logging-cc cc.log
finish

begin "ext fun declared other than C has it: an error, not a wrong answer"
printf 'ext lib "m"\next fun sqrt(x: real): real\n\nfun w(): num\n    log(sqrt(2))\n    ret 0\n' > prog.w
wl run prog.w
expect_status 1
expect_stderr "Check that each ext fun is declared as C has it"
rm -f prog.w
finish

# ==================== the editor: ide-info ====================

begin "ide-info: hovers, definitions (here and in a module), errors, unsaved text, a module alone"
mkdir -p lib
printf 'pod Circle\n    r: real\n\nfun area(c: Circle): real\n    ret 3 * c.r * c.r\n' > lib/shapes.w
# on disk: an older version; the editor's text comes on stdin
printf 'fun w()\n    log(1)\n' > prog.w
printf 'use lib.shapes\n\nfun grow(n: ref num)\n    n = n + 1\n\nfun w()\n    dec c := shapes.Circle(r: 2)\n    dec total := 0\n    grow(ref total)\n    log(shapes.area(c), c.r, nope)\n' > edited.w
verdict=$("$WLANG" ide-info prog.w < edited.w | python3 -c '
import json, sys, os
d = json.load(sys.stdin)
def at(line, col):
    for s in d["symbols"]:
        if s["line"] == line and s["column"] <= col < s["column"] + s["length"]:
            return s
problems = []
def expect(ok, what):
    if not ok: problems.append(what)
s = at(9, 5);   expect(s and s["hover"] == "fun grow(n: ref num)" and s["definition"]["line"] == 3, "call to grow: %r" % s)
s = at(9, 14);  expect(s and s["hover"] == "total: num" and s["definition"]["line"] == 8, "total: %r" % s)
s = at(4, 5);   expect(s and s["hover"] == "n: ref num" and s["definition"]["line"] == 3, "n inside grow: %r" % s)
s = at(10, 14); expect(s and s["hover"].startswith("fun shapes.area(c: shapes.Circle): real")
                       and s["definition"]["file"].endswith("lib/shapes.w") and s["definition"]["line"] == 4, "shapes.area: %r" % s)
s = at(10, 27); expect(s and s["hover"] == "r: real" and s["definition"]["file"].endswith("lib/shapes.w"), "field r: %r" % s)
s = at(7, 14);  expect(s and s["hover"].startswith("pod shapes.Circle"), "shapes.Circle value: %r" % s)
expect([x["message"] for x in d["diagnostics"]] == ["Undefined variable: '"'"'nope'"'"'"], "diagnostics: %r" % d["diagnostics"])
expect(all(x["line"] == 10 and x["file"].endswith("prog.w") for x in d["diagnostics"]), "diagnostic place: %r" % d["diagnostics"])
print("; ".join(problems) or "ok")
')
[ "$verdict" = "ok" ] || problem "$verdict"
# a module's file on its own: no w() needed, and nothing to report
[ "$("$WLANG" ide-info lib/shapes.w < lib/shapes.w | python3 -c 'import json,sys; print(len(json.load(sys.stdin)["diagnostics"]))')" = 0 ] || problem "a module alone has diagnostics"
# too many errors: still JSON, with them
printf 'fun w()\n    log(a)\n    log(b)\n    log(c)\n    log(d)\n    log(e)\n    log(f)\n' > many.w
[ "$("$WLANG" ide-info many.w < many.w | python3 -c 'import json,sys; print(len(json.load(sys.stdin)["diagnostics"]) >= 5)')" = True ] || problem "too many errors: not JSON"
# bytes that aren't UTF-8 (a file can have any), the sneaky ones too (surrogates, overlongs, past
# U+10FFFF): still JSON, and strictly UTF-8
printf 'fun w()\n    log("\xf5\xac")\n    \xfd \xed\xa0\x80 \xe0\x80\x80 \xf0\x80\x80\x80 \xf4\x90\x80\x80\n' > bytes.w
"$WLANG" ide-info bytes.w < bytes.w | python3 -c 'import json,sys; json.loads(sys.stdin.buffer.read().decode("utf-8"))' 2>/dev/null || problem "bytes that aren't UTF-8: not strict UTF-8 JSON"
# a NUL byte is text too: the same error check gives; an empty buffer is an empty file
printf 'fun w()\n    log("a\000b")\n' > nul.w
"$WLANG" ide-info nul.w < nul.w | grep -q "Unexpected byte 0x00 in text" || problem "a NUL byte: not the error check gives"
: > empty.w
[ "$("$WLANG" ide-info empty.w < empty.w 2>&1 | python3 -c 'import json,sys; print(json.load(sys.stdin)["diagnostics"])')" = "[]" ] || problem "an empty buffer"
# a module calling its own w(), checked on its own: nothing to report
printf 'fun w(): num\n    ret 1\n\nfun twice(): num\n    ret w() * 2\n' > mod.w
[ "$("$WLANG" ide-info mod.w < mod.w | python3 -c 'import json,sys; print(json.load(sys.stdin)["diagnostics"])')" = "[]" ] || problem "a module calling its w()"
# util . speed: the span covers what's written; no hover says "unknown"
mkdir -p lib && printf 'dec speed := 3\n' > lib/util.w
printf 'use lib.util\n\nfun w()\n    log(util . speed)\n' > spaced.w
"$WLANG" ide-info spaced.w < spaced.w | python3 -c '
import json, sys
d = json.load(sys.stdin)
spans = [(s["line"], s["column"], s["length"]) for s in d["symbols"] if s["hover"].startswith("util.speed")]
assert spans == [(4, 9, 12)], spans
' 2>/dev/null || problem "util . speed: the span"
# mid-typing (a syntax error: the checker hasn't run), no hover says "unknown"
printf 'fun w()\n    dec x := 1\n    dec y := (\n' > typing.w
"$WLANG" ide-info typing.w < typing.w | python3 -c '
import json, sys
d = json.load(sys.stdin)
assert any(s["hover"] == "x" for s in d["symbols"]) and not any("unknown" in s["hover"] for s in d["symbols"]), d["symbols"]
' 2>/dev/null || problem "an unknown hover mid-typing"
rm -rf lib prog.w edited.w many.w bytes.w nul.w empty.w mod.w spaced.w typing.w
finish

# ==================== the editor: wlang lsp ====================

begin "wlang lsp: an editor's session (errors, hover, definitions into modules, close, shutdown)"
verdict=$(python3 "$ROOT/tests/lsp/client.py" "$WLANG" "$CASE")
[ "$verdict" = "ok" ] || problem "$verdict"
rm -rf "$CASE"/lib "$CASE"/*.w
finish

begin "wlang lsp: messages that aren't JSON get an error, and it carries on"
verdict=$(python3 - "$WLANG" <<'PY'
import json, subprocess, sys
server = subprocess.Popen([sys.argv[1], "lsp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
def frame(body):
    return b"Content-Length: %d\r\n\r\n" % len(body) + body
messages = [b"{not json", b"[1, 2", b'{"jsonrpc":"2.0","id":7,"method":"textDocument/hover","params":{}}',
            b'{"jsonrpc":"2.0","method":"textDocument/didOpen","params":{"textDocument":{}}}',
            b'{"jsonrpc":"2.0","id":8,"method":"shutdown"}', b'{"jsonrpc":"2.0","method":"exit"}']
out, _ = server.communicate(b"".join(frame(m) for m in messages), timeout=10)
replies = []
while out:
    header, _, rest = out.partition(b"\r\n\r\n")
    length = int(header.split(b":")[1])
    replies.append(json.loads(rest[:length]))
    out = rest[length:]
codes = [r.get("error", {}).get("code") for r in replies[:2]]
ok = codes == [-32700, -32700] and replies[2] == {"jsonrpc": "2.0", "id": 7, "result": None} \
     and replies[3].get("id") == 8 and server.returncode == 0
print("ok" if ok else f"replies {replies}, exit {server.returncode}")
PY
)
[ "$verdict" = "ok" ] || problem "$verdict"
finish

# ==================== the website ====================

begin "every complete W program on the website (site/) checks, and runs where it can"
verdict=$(python3 - "$ROOT/site" "$WLANG" "$CASE" <<'PY'
import html, re, subprocess, sys, pathlib
site, wlang, case = sys.argv[1:4]
pathlib.Path(case, "lib").mkdir(exist_ok=True)
problems, n = [], 0
for page in sorted(pathlib.Path(site).glob("*.html")):
    for block in re.findall(r'<pre class="w"><code>(.*?)</code></pre>', page.read_text(), re.S):
        code = html.unescape(block)
        if code.startswith("-- lib/"):   # a module the next example uses
            pathlib.Path(case, code.split()[1]).write_text(code + "\n")
            continue
        if "fun w(" not in code:
            continue
        n += 1
        path = pathlib.Path(case, f"example{n}.w")
        path.write_text(code + "\n")
        command = "check" if "use raylib" in code else "run"   # (a window can't open here)
        result = subprocess.run([wlang, command, str(path)], capture_output=True, text=True)
        if result.returncode != 0:
            problems.append(f"{page.name} example {n}: {(result.stdout + result.stderr).strip()[:200]}")
print("; ".join(problems) if problems else f"ok {n}")
PY
)
case "$verdict" in ok*) ;; *) problem "$verdict" ;; esac
rm -rf lib example*.w
finish

# ==================== the standard library ====================

begin "use finds a standard module (and its C helper) when there's no file next to the program"
mkdir -p std lib
printf 'ext fun greet_c(): num\n\nfun greet(): num\n    ret greet_c() + 1\n' > std/greet.w
printf 'int greet_c(void) { return 41; }\n' > std/greet.c
printf 'use greet\n\nfun twice(): num\n    ret greet.greet() * 2\n' > lib/user.w
printf 'use greet\nuse lib.user\n\nfun w(): num\n    log(greet.greet(), user.twice())\n    ret 0\n' > prog.w
WLANG_STDLIB="$CASE/std" wl run prog.w
expect_status 0
expect_stdout "42 84"
rm -rf std lib prog.w
finish

begin "a local module and a standard one with the same name stay two modules"
mkdir -p std lib
printf 'fun which(): num\n    ret 7\n' > std/c.w
printf 'fun which(): num\n    ret 100\n' > c.w
printf 'use c\n\nfun which(): num\n    ret c.which()\n' > lib/d.w
# the main file's c is ./c.w; lib/d.w has no c next to it, so its c is the standard one
printf 'use lib.d\nuse c\n\nfun w(): num\n    log(c.which(), d.which())\n    ret 0\n' > prog.w
WLANG_STDLIB="std" wl run prog.w
expect_status 0
expect_stdout "100 7"
printf 'use c\nuse lib.d\n\nfun w(): num\n    log(c.which(), d.which())\n    ret 0\n' > prog.w
WLANG_STDLIB="std" wl run prog.w
expect_stdout "100 7"
rm -rf std lib c.w prog.w
finish

begin "a standard module's use lines look only in the standard library"
mkdir -p std
printf 'use b\n\nfun get(): num\n    ret b.get()\n' > std/a.w
printf 'fun get(): num\n    ret 1\n' > std/b.w
printf 'fun get(): num\n    ret 99\n' > b.w
printf 'use a\n\nfun w(): num\n    log(a.get())\n    ret 0\n' > prog.w
WLANG_STDLIB="$CASE/std" wl run prog.w
expect_stdout "1"
case "$(cat "$WORK/stdout")" in 99*) problem "the program's b.w replaced the standard library's" ;; esac
rm -rf std b.w prog.w
finish

begin "a standard module's C helper must agree with its ext funs; its errors name its real file"
mkdir -p std
printf 'ext fun greet_c(): num\n' > std/greet.w
printf 'double greet_c(void) { return 41.5; }\n' > std/greet.c
printf 'use greet\n\nfun w(): num\n    log(greet.greet_c())\n    ret 0\n' > prog.w
WLANG_STDLIB="$CASE/std" wl run prog.w
expect_status 1
expect_stderr "Check that each ext fun is declared as C has it"
printf 'fun broken(): num\n    ret "x"\n' > std/greet.w
rm std/greet.c
WLANG_STDLIB="$CASE/std" wl check prog.w
expect_stderr "Error in $(cd std && pwd -P)/greet.w on line 2"
rm -rf std prog.w
finish

begin "examples/games: Pong checks everywhere, and builds where raylib is installed"
wl check "$ROOT/examples/games/pong.w"
expect_status 0
if pkg-config --exists raylib 2>/dev/null; then
    wl build "$ROOT/examples/games/pong.w" -o pong
    expect_status 0
    expect_file pong
    rm -f pong
else
    echo "      (raylib isn't installed here: build skipped)"
fi
finish

begin "use raylib builds and links (where raylib is installed)"
if pkg-config --exists raylib 2>/dev/null; then
    printf 'use raylib\n\nfun w()\n    raylib.open(200, 100, "test")\n    loop while raylib.is_open() and false\n        raylib.begin_frame()\n        raylib.clear(raylib.black)\n        raylib.rect(1, 2, 3, 4, raylib.red)\n        raylib.number(7, 1, 1, 10, raylib.white)\n        raylib.end_frame()\n    raylib.close()\n' > game.w
    wl build game.w -o game
    expect_status 0
    expect_file game
    rm -f game.w game
else
    echo "      (raylib isn't installed here: skipped)"
fi
finish

# ==================== -O2 keeps the program's meaning ====================

# a loop with no visible effects whose condition never becomes false must keep running: C lets
# an optimizer assume such a loop ends, so wlang must not emit one the compiler may delete
begin "an endless loop with no effects keeps running at -O2"
printf 'fun w(): num\n    dec x := 1\n    loop while x > 0\n        x = x * 1\n    log("after")\n    ret 0\n' > endless.w
wl build endless.w -o endless
expect_status 0
verdict=$(python3 - "$CASE/endless" <<'PY'
import subprocess, sys
try:
    r = subprocess.run([sys.argv[1]], capture_output=True, timeout=2)
    print(f"stopped after {r.returncode} with {r.stdout!r}")
except subprocess.TimeoutExpired:
    print("still running")
PY
)
[ "$verdict" = "still running" ] || problem "expected the loop to keep running; the program $verdict"
rm -f endless.w endless
finish

# ==================== make install ====================

begin "make install and uninstall"
make -s -C "$ROOT" install DESTDIR="$CASE" PREFIX=/usr/test >"$WORK/stdout" 2>"$WORK/stderr" || problem "make install failed"
expect_files usr/test/bin/wlang usr/test/share/wlang/lib/raylib.c usr/test/share/wlang/lib/raylib.w
"$CASE/usr/test/bin/wlang" run "$GOOD" >/dev/null; [ $? = 7 ] || problem "installed wlang didn't run the program"
printf 'use raylib\n\nfun w()\n    raylib.close()\n' > "$WORK/uses_raylib.w"
"$CASE/usr/test/bin/wlang" check "$WORK/uses_raylib.w" >/dev/null 2>&1 || problem "installed wlang didn't find its standard library"
rm -f "$WORK/uses_raylib.w"
# a file of the user's next to the standard library stays
mkdir -p usr/test/share/wlang/mine && echo keep > usr/test/share/wlang/mine/user.w
make -s -C "$ROOT" uninstall DESTDIR="$CASE" PREFIX=/usr/test >/dev/null 2>&1 || problem "make uninstall failed"
expect_files usr/test/share/wlang/mine/user.w
rm -rf usr
finish

echo
echo "$pass passed, $fail failed"
if [ "$fail" -gt 0 ]; then
    for f in "${failures[@]}"; do echo "  $f"; done
    exit 1
fi
