"""A scripted language-server client: talks to `wlang lsp` as an editor would, and checks the
answers. Used by tests/driver/test.sh:  python3 tests/lsp/client.py WLANG DIR  (prints "ok" or what's wrong)."""
import json, os, subprocess, sys

wlang, folder = sys.argv[1], sys.argv[2]
os.makedirs(os.path.join(folder, "lib"), exist_ok=True)
with open(os.path.join(folder, "lib", "shapes.w"), "w") as f:
    f.write("pod Circle\n    r: real\n\nfun area(c: Circle): real\n    ret 3 * c.r * c.r\n")
main = os.path.join(folder, "main é.w")   # a space and a non-ASCII letter in the path
with open(main, "w") as f:
    f.write("fun w()\n    log(1)\n")
uri = "file://" + "".join(c if c.isalnum() or c in "/-._~" else "".join(f"%{b:02X}" for b in c.encode()) for c in main)

server = subprocess.Popen([wlang, "lsp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
problems = []
next_id = 0

def send(message):
    body = json.dumps(message).encode()
    server.stdin.write(b"Content-Length: %d\r\n\r\n" % len(body) + body)
    server.stdin.flush()

def receive():
    length = None
    while True:
        line = server.stdout.readline()
        if not line:
            raise EOFError("the server closed its output")
        if line in (b"\r\n", b"\n"):
            break
        if line.lower().startswith(b"content-length:"):
            length = int(line.split(b":")[1])
    return json.loads(server.stdout.read(length))

def request(method, params):
    global next_id
    next_id += 1
    send({"jsonrpc": "2.0", "id": next_id, "method": method, "params": params})
    while True:
        message = receive()
        if message.get("id") == next_id:
            return message

def notify(method, params):
    send({"jsonrpc": "2.0", "method": method, "params": params})

def expect(ok, what):
    if not ok:
        problems.append(what)

try:
    init = request("initialize", {"processId": None, "rootUri": None, "capabilities": {}})
    caps = init["result"]["capabilities"]
    expect(caps.get("hoverProvider") and caps.get("definitionProvider") and caps.get("textDocumentSync") == 1, f"capabilities: {caps}")
    notify("initialized", {})

    # opened with an error: one diagnostic, on its line
    text = "use lib.shapes\n\nfun w()\n    dec c := shapes.Circle(r: 2)\n    log(nope)\n"
    notify("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "w", "version": 1, "text": text}})
    diagnostics = receive()
    expect(diagnostics["method"] == "textDocument/publishDiagnostics", f"after didOpen: {diagnostics}")
    found = diagnostics["params"]["diagnostics"]
    expect(len(found) == 1 and found[0]["range"]["start"]["line"] == 4 and "nope" in found[0]["message"], f"diagnostics: {found}")

    # fixed: none; then hover and definition (Δ: a UTF-16 character before the names on line 5)
    text = "use lib.shapes\n\nfun w()\n    dec c := shapes.Circle(r: 2)\n    log(\"Δ\", shapes.area(c), c.r)\n"
    notify("textDocument/didChange", {"textDocument": {"uri": uri, "version": 2}, "contentChanges": [{"text": text}]})
    diagnostics = receive()
    expect(diagnostics["params"]["diagnostics"] == [], f"after the fix: {diagnostics['params']['diagnostics']}")

    line = 'log("Δ", shapes.area(c), c.r)'
    at = 4 + line.index("area") + 1                 # UTF-16 characters: Δ is one
    hover = request("textDocument/hover", {"textDocument": {"uri": uri}, "position": {"line": 4, "character": at}})
    value = (hover.get("result") or {}).get("contents", {}).get("value", "")
    expect("fun shapes.area(c: shapes.Circle): real" in value, f"hover on shapes.area: {hover}")
    rng = (hover.get("result") or {}).get("range", {})
    expect(rng.get("start", {}).get("character") == 4 + line.index("shapes.area"), f"hover range: {rng}")

    definition = request("textDocument/definition", {"textDocument": {"uri": uri}, "position": {"line": 4, "character": at}})
    result = definition.get("result") or {}
    expect(result.get("uri", "").endswith("lib/shapes.w") and result["range"]["start"]["line"] == 3, f"definition of area: {definition}")

    c_at = 4 + line.index("c.r")
    definition = request("textDocument/definition", {"textDocument": {"uri": uri}, "position": {"line": 4, "character": c_at}})
    result = definition.get("result") or {}
    expect(result.get("uri") == uri and result["range"]["start"]["line"] == 3 and result["range"]["start"]["character"] == 8,
           f"definition of c: {definition}")

    nothing = request("textDocument/hover", {"textDocument": {"uri": uri}, "position": {"line": 1, "character": 0}})
    expect(nothing.get("result") is None, f"hover on an empty line: {nothing}")
    unknown = request("textDocument/completion", {"textDocument": {"uri": uri}, "position": {"line": 4, "character": 4}})
    expect(unknown.get("error", {}).get("code") == -32601, f"an unsupported request: {unknown}")

    notify("textDocument/didClose", {"textDocument": {"uri": uri}})
    cleared = receive()
    expect(cleared["params"]["diagnostics"] == [], f"after close: {cleared}")

    # a character outside the BMP (two UTF-16 units) before a name; CRLF line ends
    text = 'fun w()\r\n    dec n := 1\r\n    log("\U0001F600", n)\r\n'
    emoji_uri = uri.replace("main", "emoji")
    notify("textDocument/didOpen", {"textDocument": {"uri": emoji_uri, "languageId": "w", "version": 1, "text": text}})
    expect(receive()["params"]["diagnostics"] == [], "CRLF text has no errors")
    at = len('    log("') + 2 + len('", ')                  # the emoji counts 2
    hover = request("textDocument/hover", {"textDocument": {"uri": emoji_uri}, "position": {"line": 2, "character": at}})
    expect("n: num" in ((hover.get("result") or {}).get("contents", {}).get("value", "")), f"hover past an emoji: {hover}")

    # an untitled buffer (not on disk): its errors still show
    notify("textDocument/didOpen", {"textDocument": {"uri": "untitled:Untitled-1", "languageId": "w", "version": 1,
                                                      "text": "fun w()\n    log(nope)\n"}})
    found = receive()["params"]["diagnostics"]
    expect(len(found) == 1 and "nope" in found[0]["message"] and found[0]["range"]["start"]["line"] == 1, f"untitled: {found}")

    # a NUL in the text: an error after it is still found
    notify("textDocument/didOpen", {"textDocument": {"uri": "untitled:Untitled-2", "languageId": "w", "version": 1,
                                                      "text": "fun w()\n    log(\"a\u0000b\")\n    log(nope)\n"}})
    found = receive()["params"]["diagnostics"]
    expect(any(d["range"]["start"]["line"] == 1 for d in found), f"a NUL: {found}")

    # a request sent as a notification (no id) gets no answer: the next answer is the next request's
    send({"jsonrpc": "2.0", "method": "textDocument/hover", "params": {"textDocument": {"uri": uri}, "position": {"line": 0, "character": 0}}})
    expect(request("textDocument/hover", {"textDocument": {"uri": "untitled:Untitled-1"}, "position": {"line": 0, "character": 4}}).get("id") == next_id,
           "a notification was answered")

    # a big file: answered in good time (quadratic parsing took minutes)
    big = "fun w()\n" + "".join(f"    dec v{i} := {i}\n" for i in range(5000))
    import time
    started = time.time()
    notify("textDocument/didOpen", {"textDocument": {"uri": "untitled:Big", "languageId": "w", "version": 1, "text": big}})
    receive()
    hover = request("textDocument/hover", {"textDocument": {"uri": "untitled:Big"}, "position": {"line": 4000, "character": 9}})
    took = time.time() - started
    expect(took < 10 and "v3999: num" in ((hover.get("result") or {}).get("contents", {}).get("value", "")), f"a 5000-line file: {took:.1f}s, {hover}")

    expect(request("shutdown", None).get("result", "x") is None, "shutdown")
    notify("exit", None)
    expect(server.wait(timeout=5) == 0, "exit code after shutdown")
except Exception as e:
    problems.append(f"{type(e).__name__}: {e}")
    server.kill()

print("; ".join(problems) or "ok")
