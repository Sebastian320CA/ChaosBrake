#!/usr/bin/env python3
"""
ChaosBrake dashboard (runs on the host, not on QNX).

Receives the UDP/JSON telemetry sent by the QNX 'telemetry' process and serves
a live web page at http://127.0.0.1:8080. Python standard library only.

Usage: python3 dashboard/app.py [--udp-host 0.0.0.0] [--udp-port 5005] [--http-port 8080]
"""
import argparse
import json
import socket
import sys
import threading
import time
from collections import deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

STATIC_DIR = Path(__file__).resolve().parent / "static"

# Only these files are served; anything else is a 404 (no path traversal).
STATIC_ROUTES = {
    "/": ("index.html", "text/html; charset=utf-8"),
    "/index.html": ("index.html", "text/html; charset=utf-8"),
    "/style.css": ("style.css", "text/css; charset=utf-8"),
    "/app.js": ("app.js", "application/javascript; charset=utf-8"),
}

STATE_NAMES = {0: "CLEAR", 1: "WARN", 2: "BRAKE", 3: "FAULT"}
STATE_BRAKE = 2
TTC_NONE = 0xFFFFFFFF
ONLINE_TIMEOUT_S = 0.5      # no data for 0.5 s = disconnected
NEW_RUN_JUMP_MM = 1000      # distance jumps back up by > 1 m = a new run started
SAMPLE_FIELDS = ("seq", "speed", "dist", "state", "ttc", "lat", "link")
PUSH_PERIOD_S = 0.1         # 10 updates per second to the browser
MAX_HISTORY = 6000          # samples kept per run (60 s at 100 Hz)
MAX_HISTORY_SENT = 400      # points sent to the browser for the run timeline


def as_int(msg, key):
    """Returns msg[key] if it is an integer; raises ValueError otherwise."""
    v = msg.get(key)
    if not isinstance(v, int) or isinstance(v, bool):
        raise ValueError(key)
    return v


def decimate(points, limit):
    """Keeps at most 'limit' evenly spaced points, always including the last one.
    Points where the AEB link was lost are always kept so gaps stay visible."""
    if len(points) <= limit:
        return points
    step = -(-len(points) // limit)          # ceiling division
    out = [p for i, p in enumerate(points) if i % step == 0 or not p[4]]
    if out[-1] is not points[-1]:
        out.append(points[-1])
    return out


def percentile(sorted_values, p):
    if not sorted_values:
        return None
    i = min(len(sorted_values) - 1, (len(sorted_values) * p) // 100)
    return sorted_values[i]


class Telemetry:
    """Latest state received. Shared by the UDP thread and the HTTP threads."""

    def __init__(self):
        self.lock = threading.Lock()
        self.sample = None
        self.last_rx = 0.0
        self.lat = deque(maxlen=300)          # last ~3 s at 100 Hz
        self.events = deque(maxlen=50)
        self.recoveries = deque(maxlen=1000)  # recovery times, us
        self.packets = 0
        self.bad = 0
        self.run_id = 0
        self.run = None

    def _start_run(self, now):
        self.run_id += 1
        self.run = {"id": self.run_id, "samples": 0, "lost": 0,
                    "brake_at_mm": None, "started": now, "faults": 0,
                    "history": [], "events": []}
        self.lat.clear()

    def update(self, msg):
        kind = msg.get("t")
        now = time.time()
        if kind == "sample":
            s = {k: as_int(msg, k) for k in SAMPLE_FIELDS}
            with self.lock:
                prev = self.sample
                if prev is None or s["dist"] > prev["dist"] + NEW_RUN_JUMP_MM:
                    self._start_run(now)
                run = self.run
                run["samples"] += 1
                if not s["link"]:
                    run["lost"] += 1
                elif s["speed"] > 0:          # the final "stopped" sample has no latency
                    self.lat.append(s["lat"])
                if s["link"] and s["state"] == STATE_BRAKE and run["brake_at_mm"] is None:
                    run["brake_at_mm"] = s["dist"]
                if len(run["history"]) < MAX_HISTORY:
                    # [t (s since run start), speed km/h, distance m, state, link]
                    run["history"].append([round(now - run["started"], 2),
                                           round(s["speed"] * 0.0036, 1),
                                           round(s["dist"] / 1000.0, 2),
                                           s["state"], s["link"]])
                self.sample = s
                self.last_rx = now
                self.packets += 1
        elif kind == "event":
            ev = msg.get("kind")
            value = as_int(msg, "value")
            if ev == "aeb_died":
                text = "AEB died (signal %d)" % value
            elif ev == "aeb_recovered":
                text = "AEB recovered in %.2f ms" % (value / 1000.0)
            else:
                raise ValueError("unknown event")
            with self.lock:
                if ev == "aeb_recovered":
                    self.recoveries.append(value)
                elif self.run is not None:
                    self.run["faults"] += 1
                if self.run is not None:
                    self.run["events"].append({"t": round(now - self.run["started"], 2),
                                               "kind": ev, "value": value})
                self.events.appendleft(
                    {"time": time.strftime("%H:%M:%S"), "kind": ev, "value": value,
                     "text": text})
                self.packets += 1
        else:
            raise ValueError("unknown message type")

    def count_bad(self):
        with self.lock:
            self.bad += 1

    def snapshot(self):
        with self.lock:
            s = dict(self.sample) if self.sample else None
            lat = list(self.lat)
            events = list(self.events)
            recoveries = sorted(self.recoveries)
            run = dict(self.run) if self.run else None
            if run:
                run["history"] = list(run["history"])
                run["events"] = list(run["events"])
            last_rx = self.last_rx
            packets, bad = self.packets, self.bad

        now = time.time()
        srt = sorted(lat)
        out = {
            "online": last_rx > 0 and (now - last_rx) < ONLINE_TIMEOUT_S,
            "sample": None,
            "lat": lat[-200:],
            "p50": percentile(srt, 50),
            "p99": percentile(srt, 99),
            "max": srt[-1] if srt else None,
            "events": events,
            "recovery": {
                "count": len(recoveries),
                "p50_us": percentile(recoveries, 50),
                "max_us": recoveries[-1] if recoveries else None,
            },
            "run": None,
            "packets": packets,
            "bad": bad,
        }
        if s:
            out["sample"] = {
                "seq": s["seq"],
                "speed_kmh": round(s["speed"] * 0.0036, 1),   # mm/s -> km/h
                "dist_m": round(s["dist"] / 1000.0, 2),
                "state": STATE_NAMES.get(s["state"], "?"),
                "ttc_s": None if s["ttc"] == TTC_NONE else round(s["ttc"] / 1e6, 2),
                "lat_us": s["lat"],
                "link": bool(s["link"]),
            }
        if run:
            end = last_rx if not out["online"] else now
            out["run"] = {
                "id": run["id"],
                "samples": run["samples"],
                "lost": run["lost"],
                "faults": run["faults"],
                "brake_at_m": None if run["brake_at_mm"] is None
                else round(run["brake_at_mm"] / 1000.0, 2),
                "elapsed_s": round(max(0.0, end - run["started"]), 1),
                "history": decimate(run["history"], MAX_HISTORY_SENT),
                "events": run["events"],
            }
        return out


def udp_loop(sock, tel):
    while True:
        data, _addr = sock.recvfrom(2048)
        try:
            msg = json.loads(data.decode("utf-8"))
            if not isinstance(msg, dict):
                raise ValueError("not a JSON object")
            tel.update(msg)
        except (ValueError, UnicodeDecodeError):
            tel.count_bad()


class Handler(BaseHTTPRequestHandler):
    tel = None

    def _common_headers(self):
        self.send_header("Cache-Control", "no-cache")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Content-Security-Policy", "default-src 'self'")

    def do_GET(self):
        path = self.path.split("?", 1)[0]
        if path == "/events":
            self._stream_events()
            return
        route = STATIC_ROUTES.get(path)
        if route is None:
            self.send_error(404)
            return
        filename, content_type = route
        try:
            body = (STATIC_DIR / filename).read_bytes()
        except OSError:
            self.send_error(500, "static file missing: %s" % filename)
            return
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self._common_headers()
        self.end_headers()
        self.wfile.write(body)

    def _stream_events(self):
        """Server-Sent Events: pushes the current snapshot several times per second."""
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self._common_headers()
        self.end_headers()
        try:
            while True:
                payload = json.dumps(self.tel.snapshot())
                self.wfile.write(("data: " + payload + "\n\n").encode("utf-8"))
                self.wfile.flush()
                time.sleep(PUSH_PERIOD_S)
        except (BrokenPipeError, ConnectionResetError):
            pass                         # the browser closed the page

    def log_message(self, fmt, *args):
        pass                             # no line per request


def main():
    ap = argparse.ArgumentParser(description="ChaosBrake dashboard")
    ap.add_argument("--udp-host", default="0.0.0.0")
    ap.add_argument("--udp-port", type=int, default=5005)
    ap.add_argument("--http-port", type=int, default=8080)
    args = ap.parse_args()

    if not (STATIC_DIR / "index.html").is_file():
        sys.exit("Static files not found in %s" % STATIC_DIR)

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        sock.bind((args.udp_host, args.udp_port))
    except OSError as e:
        sys.exit("Could not open UDP %s:%d (%s). Is another receiver running?"
                 % (args.udp_host, args.udp_port, e))

    tel = Telemetry()
    threading.Thread(target=udp_loop, args=(sock, tel), daemon=True).start()

    Handler.tel = tel
    srv = ThreadingHTTPServer(("127.0.0.1", args.http_port), Handler)
    print("Telemetry on UDP %s:%d" % (args.udp_host, args.udp_port))
    print("Open http://127.0.0.1:%d in a browser (Ctrl+C to quit)" % args.http_port)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
