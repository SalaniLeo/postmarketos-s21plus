#!/usr/bin/env python3
# Evaluate JS in Steam's CEF pages via the DevTools protocol (needs Steam/.cef-enable-remote-debugging, port 8080).
# Usage: cdp-eval.py list | cdp-eval.py <title-substring> '<js expression>'
#        cdp-eval.py <title-substring> --metrics [SECONDS]   (Performance.getMetrics deltas: layouts, style recalcs, script time)
#        cdp-eval.py --calm   (until Steam exits: pause CSS animations running 10 s or more in total, incl. infinite
#                              ones, in every Steam page. Any running animation makes Chromium redraw the whole UI
#                              (~10k GPU jobs/s, GPU at full clock): the home banner's 25 s x2 zoom and the focused
#                              tile's 1.2 s x20 pulse took the GPU from 43 to 82 C in ~40 s on a static-looking screen.)
import base64, json, os, socket, struct, sys, urllib.request

PORT = 8080

def targets():
    return json.load(urllib.request.urlopen(f"http://127.0.0.1:{PORT}/json"))

def ws_session(url):
    host, path = url[len("ws://"):].split("/", 1)
    h, p = host.split(":")
    s = socket.create_connection((h, int(p)), timeout=10)
    key = base64.b64encode(os.urandom(16)).decode()
    s.send((f"GET /{path} HTTP/1.1\r\nHost: {host}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
    buf = b""
    while b"\r\n\r\n" not in buf:
        buf += s.recv(4096)
    state = {"data": buf.split(b"\r\n\r\n", 1)[1], "id": 0}

    def call(method, params=None):
        state["id"] += 1
        send(s, json.dumps({"id": state["id"], "method": method, "params": params or {}}).encode())
        while True:
            r = recv(s, state)
            if r.get("id") == state["id"]:
                return r.get("result", r)
    return call

def send(s, msg):
    mask = os.urandom(4)
    n = len(msg)
    hdr = bytes([0x81]) + (bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack(">H", n) if n < 65536
                           else bytes([0x80 | 127]) + struct.pack(">Q", n))
    s.send(hdr + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(msg)))

def recv(s, state):
    data = state["data"]
    while len(data) < 2:
        data += s.recv(65536)
    n = data[1] & 0x7f
    off = 2
    if n == 126:
        while len(data) < 4: data += s.recv(65536)
        n = struct.unpack(">H", data[2:4])[0]; off = 4
    elif n == 127:
        while len(data) < 10: data += s.recv(65536)
        n = struct.unpack(">Q", data[2:10])[0]; off = 10
    while len(data) < off + n:
        data += s.recv(65536)
    frame, state["data"] = data[off:off + n], data[off + n:]
    return json.loads(frame)

CALM_JS = """(() => {
  if (window.__t2sCalmV === 2) return 'present';
  clearInterval(window.__t2sCalm);
  window.__t2sCalmV = 2;
  window.__t2sCalm = setInterval(() => {
    for (const a of document.getAnimations()) {
      const t = a.effect && a.effect.getTiming();
      if (a.playState !== 'running' || !t || typeof t.duration !== 'number') continue;
      if (t.duration * t.iterations >= 10000) a.pause();
    }
  }, 500);
  return 'installed';
})()"""

if sys.argv[1] == "--calm":
    import time
    start, last_ok = time.time(), None
    while True:
        try:
            ts = targets()
            last_ok = time.time()
        except OSError:
            if (last_ok and time.time() - last_ok > 30) or (not last_ok and time.time() - start > 300):
                break
            time.sleep(2)
            continue
        for t in ts:
            if t.get("type") != "page" or "webSocketDebuggerUrl" not in t:
                continue
            try:
                r = ws_session(t["webSocketDebuggerUrl"])("Runtime.evaluate", {"expression": CALM_JS, "returnByValue": True})
                v = r.get("result", {}).get("value")
                if v == "installed":
                    print(time.strftime("%T"), "calm installed in", t.get("title"), flush=True)
            except (OSError, ValueError):
                pass
        time.sleep(5)
elif sys.argv[1] == "list":
    for t in targets():
        print(t.get("type"), "|", t.get("title"), "|", t.get("url")[:80])
else:
    for t in targets():
        if sys.argv[1] in t.get("title", "") and "webSocketDebuggerUrl" in t:
            print("==", t["title"])
            call = ws_session(t["webSocketDebuggerUrl"])
            if sys.argv[2] == "--metrics":
                import time
                call("Performance.enable")
                m0 = {m["name"]: m["value"] for m in call("Performance.getMetrics")["metrics"]}
                time.sleep(float(sys.argv[3]) if len(sys.argv) > 3 else 3)
                m1 = {m["name"]: m["value"] for m in call("Performance.getMetrics")["metrics"]}
                dt = m1["Timestamp"] - m0["Timestamp"]
                for k in ("LayoutCount", "RecalcStyleCount", "LayoutDuration", "RecalcStyleDuration", "ScriptDuration", "TaskDuration"):
                    print(f"  {k}: {(m1[k] - m0[k]) / dt:.2f}/s")
            else:
                print(json.dumps(call("Runtime.evaluate", {"expression": sys.argv[2], "returnByValue": True,
                                                           "awaitPromise": True}), indent=1)[:4000])
