#!/usr/bin/env python3
"""Chrome frame-time probe over the DevTools protocol (stdlib only).

    python3 eval/chrome/frames.py --port 9222 --duration 30 --out frames.csv --label percept

Expects a Chrome started with --remote-debugging-port=PORT showing
eval/chrome/anim.html. Calls window.__start(), waits --duration seconds, calls
window.__stop() and appends

    label,p50,p95,p99,n,long_frames

to --out (frame intervals in ms; long_frames = intervals above 33.3 ms, i.e.
at least one dropped frame at 60 Hz). Pure helpers (summarize, ws_*) are
importable without a running Chrome; tests/test_frames.py covers them.
"""
import argparse
import base64
import json
import os
import socket
import struct
import sys
import time
import urllib.request
from urllib.parse import urlparse

LONG_FRAME_MS = 33.3


# ---- pure helpers -----------------------------------------------------------

def percentile(sorted_vals, q):
    if not sorted_vals:
        return 0.0
    k = (len(sorted_vals) - 1) * q
    lo, hi = int(k), min(int(k) + 1, len(sorted_vals) - 1)
    return sorted_vals[lo] + (sorted_vals[hi] - sorted_vals[lo]) * (k - lo)


def summarize(intervals_ms):
    xs = sorted(float(x) for x in intervals_ms)
    return {
        "n": len(xs),
        "p50": percentile(xs, 0.50),
        "p95": percentile(xs, 0.95),
        "p99": percentile(xs, 0.99),
        "long_frames": sum(1 for x in xs if x > LONG_FRAME_MS),
    }


def ws_encode_text(text):
    """One masked client text frame (RFC 6455 section 5.2)."""
    payload = text.encode("utf-8")
    n = len(payload)
    head = bytearray([0x81])           # FIN + opcode text
    if n < 126:
        head.append(0x80 | n)
    elif n < 65536:
        head.append(0x80 | 126)
        head += struct.pack(">H", n)
    else:
        head.append(0x80 | 127)
        head += struct.pack(">Q", n)
    mask = os.urandom(4)
    masked = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
    return bytes(head) + mask + masked


def ws_decode(buf):
    """Decode one complete frame from buf -> (text or None, remaining bytes).

    None means the frame is incomplete; the caller reads more and retries.
    Control frames (ping/close) yield "" so the caller can skip them."""
    if len(buf) < 2:
        return None, buf
    opcode = buf[0] & 0x0F
    masked = buf[1] & 0x80
    n = buf[1] & 0x7F
    pos = 2
    if n == 126:
        if len(buf) < 4:
            return None, buf
        n = struct.unpack(">H", buf[2:4])[0]
        pos = 4
    elif n == 127:
        if len(buf) < 10:
            return None, buf
        n = struct.unpack(">Q", buf[2:10])[0]
        pos = 10
    if masked:
        if len(buf) < pos + 4:
            return None, buf
        mask = buf[pos:pos + 4]
        pos += 4
    if len(buf) < pos + n:
        return None, buf
    payload = buf[pos:pos + n]
    if masked:
        payload = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
    rest = buf[pos + n:]
    if opcode in (0x1, 0x0):
        return payload.decode("utf-8"), rest
    return "", rest


# ---- DevTools client ----------------------------------------------------------

class DevTools:
    def __init__(self, ws_url, timeout=10.0):
        u = urlparse(ws_url)
        self.sock = socket.create_connection((u.hostname, u.port), timeout=timeout)
        key = base64.b64encode(os.urandom(16)).decode()
        req = ("GET %s HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n") % (u.path, u.hostname, u.port, key)
        self.sock.sendall(req.encode())
        buf = b""
        while b"\r\n\r\n" not in buf:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise RuntimeError("websocket handshake: connection closed")
            buf += chunk
        head, self.buf = buf.split(b"\r\n\r\n", 1)
        if b" 101 " not in head.split(b"\r\n", 1)[0]:
            raise RuntimeError("websocket handshake failed: %r" % head.split(b"\r\n", 1)[0])
        self.next_id = 1

    def call(self, method, **params):
        msg_id = self.next_id
        self.next_id += 1
        self.sock.sendall(ws_encode_text(json.dumps({"id": msg_id, "method": method, "params": params})))
        while True:
            text, self.buf = ws_decode(self.buf)
            if text is None:
                chunk = self.sock.recv(65536)
                if not chunk:
                    raise RuntimeError("websocket closed")
                self.buf += chunk
                continue
            if not text:
                continue
            msg = json.loads(text)
            if msg.get("id") == msg_id:
                if "error" in msg:
                    raise RuntimeError("%s: %s" % (method, msg["error"]))
                return msg.get("result", {})

    def evaluate(self, expression):
        r = self.call("Runtime.evaluate", expression=expression, returnByValue=True, awaitPromise=True)
        if "exceptionDetails" in r:
            raise RuntimeError("evaluate %r: %s" % (expression, r["exceptionDetails"].get("text")))
        return r.get("result", {}).get("value")

    def close(self):
        self.sock.close()


def page_ws_url(port, match="anim.html"):
    with urllib.request.urlopen("http://127.0.0.1:%d/json" % port, timeout=5) as f:
        targets = json.load(f)
    pages = [t for t in targets if t.get("type") == "page"]
    for t in pages:
        if match in t.get("url", ""):
            return t["webSocketDebuggerUrl"]
    if pages:
        return pages[0]["webSocketDebuggerUrl"]
    raise RuntimeError("no page target on port %d" % port)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", type=int, default=9222)
    ap.add_argument("--duration", type=float, default=30.0)
    ap.add_argument("--out", required=True)
    ap.add_argument("--label", default="")
    a = ap.parse_args()

    dt = DevTools(page_ws_url(a.port))
    try:
        if dt.evaluate("typeof window.__start === 'function'") is not True:
            sys.exit("page does not define __start(): load eval/chrome/anim.html")
        dt.evaluate("window.__start()")
        time.sleep(a.duration)
        raw = dt.evaluate("JSON.stringify(window.__stop())")
    finally:
        dt.close()
    s = summarize(json.loads(raw))
    new = not os.path.exists(a.out) or os.path.getsize(a.out) == 0
    with open(a.out, "a") as f:
        if new:
            f.write("label,p50,p95,p99,n,long_frames\n")
        f.write("%s,%.2f,%.2f,%.2f,%d,%d\n" % (a.label, s["p50"], s["p95"], s["p99"], s["n"], s["long_frames"]))
    print("%s: n=%d p50=%.2f p95=%.2f p99=%.2f long=%d" % (a.label or "frames", s["n"], s["p50"], s["p95"], s["p99"], s["long_frames"]))


if __name__ == "__main__":
    main()
