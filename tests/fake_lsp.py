#!/usr/bin/env python3
# a stand-in language server for tests/smart.c
import sys, json
def send(o):
    b = json.dumps(o).encode()
    sys.stdout.buffer.write(b"Content-Length: %d\r\n\r\n" % len(b) + b); sys.stdout.buffer.flush()
seen, ready = "", False
while True:
    n = 0
    while True:
        h = sys.stdin.buffer.readline()
        if not h: sys.exit()
        if h == b"\r\n": break
        if h.lower().startswith(b"content-length:"): n = int(h.split(b":")[1])
    m = json.loads(sys.stdin.buffer.read(n))
    method = m.get("method")
    if method == "initialize":
        send({"jsonrpc": "2.0", "id": "cfg", "method": "workspace/configuration", "params": {"items": [{}, {}]}})
        send({"jsonrpc": "2.0", "id": m["id"], "result": {"capabilities": {}}})
    elif method == "initialized": ready = True
    elif method == "textDocument/didOpen": seen = m["params"]["textDocument"]["text"]
    elif method == "textDocument/didChange": seen = m["params"]["contentChanges"][0]["text"]
    elif method == "textDocument/definition":
        send({"jsonrpc": "2.0", "id": m["id"], "result": {"ready": ready, "text": seen}})
