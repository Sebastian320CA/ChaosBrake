#!/usr/bin/env python3
"""
ChaosBrake dashboard (corre en el host, no en QNX).

Recibe la telemetria UDP/JSON del proceso 'telemetry' de QNX y la muestra
en el navegador en http://127.0.0.1:8080
Solo usa la biblioteca estandar de Python.
"""
import argparse
import json
import socket
import sys
import threading
import time
from collections import deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

NL = chr(10)            # salto de linea (evita escribir la secuencia de escape)
STATE_NAMES = {0: "CLEAR", 1: "WARN", 2: "BRAKE", 3: "FAULT"}
TTC_NONE = 0xFFFFFFFF
ONLINE_TIMEOUT_S = 0.5  # sin datos durante 0.5 s = desconectado
SAMPLE_FIELDS = ("seq", "speed", "dist", "state", "ttc", "lat", "link")

def as_int(msg, key):
    """Devuelve msg[key] si es un entero; si no, lanza ValueError."""
    v = msg.get(key)
    if not isinstance(v, int) or isinstance(v, bool):
        raise ValueError(key)
    return v

class Telemetry:
    """Ultimo estado recibido. La comparten el hilo UDP y los hilos HTTP."""

    def __init__(self):
        self.lock = threading.Lock()
        self.sample = None
        self.last_rx = 0.0
        self.lat = deque(maxlen=300)    # ultimos ~3 s a 100 Hz
        self.events = deque(maxlen=20)
        self.packets = 0
        self.bad = 0

    def update(self, msg):
        kind = msg.get("t")
        if kind == "sample":
            s = {k: as_int(msg, k) for k in SAMPLE_FIELDS}
            with self.lock:
                self.sample = s
                self.last_rx = time.time()
                self.packets += 1
                if s["link"]:
                    self.lat.append(s["lat"])
        elif kind == "event":
            ev = msg.get("kind")
            value = as_int(msg, "value")
            if ev == "aeb_died":
                text = "AEB murio (senal %d)" % value
            elif ev == "aeb_recovered":
                text = "AEB recuperado en %.2f ms" % (value / 1000.0)
            else:
                raise ValueError("evento desconocido")
            with self.lock:
                self.events.appendleft(
                    {"time": time.strftime("%H:%M:%S"), "kind": ev, "text": text})
                self.packets += 1
        else:
            raise ValueError("tipo desconocido")

    def count_bad(self):
        with self.lock:
            self.bad += 1

    def snapshot(self):
        with self.lock:
            s = dict(self.sample) if self.sample else None
            lat = list(self.lat)
            events = list(self.events)
            last_rx = self.last_rx
            packets, bad = self.packets, self.bad

        srt = sorted(lat)
        out = {
            "online": last_rx > 0 and (time.time() - last_rx) < ONLINE_TIMEOUT_S,
            "sample": None,
            "lat": lat[-150:],
            "p50": srt[len(srt) // 2] if srt else None,
            "p99": srt[min(len(srt) - 1, (len(srt) * 99) // 100)] if srt else None,
            "max": srt[-1] if srt else None,
            "events": events,
            "packets": packets,
            "bad": bad,
        }
        if s:
            out["sample"] = {
                "speed_kmh": round(s["speed"] * 0.0036, 1),   # mm/s -> km/h
                "dist_m": round(s["dist"] / 1000.0, 2),
                "state": STATE_NAMES.get(s["state"], "?"),
                "ttc_s": None if s["ttc"] == TTC_NONE else round(s["ttc"] / 1e6, 2),
                "lat_us": s["lat"],
                "link": bool(s["link"]),
            }
        return out

def udp_loop(sock, tel):
    while True:
        data, _addr = sock.recvfrom(2048)
        try:
            msg = json.loads(data.decode("utf-8"))
            if not isinstance(msg, dict):
                raise ValueError("no es un objeto JSON")
            tel.update(msg)
        except (ValueError, UnicodeDecodeError):
            tel.count_bad()

class Handler(BaseHTTPRequestHandler):
    tel = None

    def do_GET(self):
        if self.path == "/":
            body = PAGE.encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        elif self.path == "/events":
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.send_header("Cache-Control", "no-cache")
            self.end_headers()
            try:
                while True:
                    payload = json.dumps(self.tel.snapshot())
                    self.wfile.write(("data: " + payload + NL + NL).encode("utf-8"))
                    self.wfile.flush()
                    time.sleep(0.1)          # 10 actualizaciones por segundo
            except (BrokenPipeError, ConnectionResetError):
                pass                         # el navegador cerro la pagina
        else:
            self.send_error(404)

    def log_message(self, fmt, *args):
        pass                                 # sin una linea por peticion

PAGE = r"""<!doctype html>
<html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ChaosBrake</title>
<style>
body{font-family:system-ui,sans-serif;background:#111;color:#eee;margin:0;padding:16px}
h1{margin:0 0 12px;font-size:22px}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:12px;margin-top:12px}
.card{background:#1d1d1d;border-radius:8px;padding:12px}
.label{color:#999;font-size:13px}
.big{font-size:36px;font-weight:bold}
#state{text-align:center;font-size:44px;font-weight:bold;border-radius:8px;padding:16px}
.CLEAR{background:#1b5e20}.WARN{background:#f9a825;color:#111}
.BRAKE{background:#c62828}.FAULT{background:#6a1b9a}.OFF{background:#424242}
.bar{height:14px;background:#333;border-radius:7px;overflow:hidden;margin-top:6px}
#distbar{height:100%;background:#4fc3f7;width:0}
#link.ok{color:#66bb6a} #link.down{color:#ef5350}
canvas{width:100%;height:160px;background:#181818;border-radius:6px}
ul{list-style:none;padding:0;margin:0;max-height:200px;overflow:auto;font-family:monospace;font-size:13px}
li.aeb_died{color:#ef5350} li.aeb_recovered{color:#66bb6a}
</style></head><body>
<h1>ChaosBrake &middot; AEB en QNX 8.0 <span id="link" class="down">&#9679; sin datos</span></h1>
<div id="state" class="OFF">---</div>
<div class="grid">
 <div class="card"><div class="label">Velocidad</div><div class="big"><span id="speed">-</span> km/h</div></div>
 <div class="card"><div class="label">Distancia al obstaculo</div><div class="big"><span id="dist">-</span> m</div><div class="bar"><div id="distbar"></div></div></div>
 <div class="card"><div class="label">Tiempo a colision</div><div class="big"><span id="ttc">-</span> s</div></div>
 <div class="card"><div class="label">Latencia sensor &rarr; decision (us)</div><div class="big" id="lat">-</div>
  <div class="label">p50 <span id="p50">-</span> &middot; p99 <span id="p99">-</span> &middot; max <span id="max">-</span></div></div>
</div>
<div class="grid">
 <div class="card"><div class="label">Latencia (ultimas muestras)</div><canvas id="chart" width="600" height="160"></canvas></div>
 <div class="card"><div class="label">Eventos del Guardian</div><ul id="events"></ul></div>
</div>
<p class="label">Escenario simulado por el proceso sim, en QNX 8.0 sobre QEMU/KVM.
Paquetes: <span id="pk">0</span> &middot; descartados: <span id="bad">0</span></p>
<script>
const $ = id => document.getElementById(id);
const START_DIST_M = 80;
const fmt = v => (v === null || v === undefined) ? "-" : v;

function drawChart(lat) {
  const c = $("chart"), g = c.getContext("2d");
  g.clearRect(0, 0, c.width, c.height);
  if (!lat.length) return;
  const top = Math.max(100, ...lat);
  g.strokeStyle = "#4fc3f7";
  g.beginPath();
  lat.forEach((v, i) => {
    const x = i * c.width / Math.max(1, lat.length - 1);
    const y = c.height - (v / top) * (c.height - 14);
    if (i === 0) g.moveTo(x, y); else g.lineTo(x, y);
  });
  g.stroke();
  g.fillStyle = "#999";
  g.font = "12px monospace";
  g.fillText(top + " us", 4, 12);
}

function render(d) {
  const link = $("link");
  link.className = d.online ? "ok" : "down";
  link.textContent = d.online ? "● en vivo" : "● sin datos";

  const s = d.sample, st = $("state");
    if (s && d.online) {
    st.className = s.link ? s.state : "OFF";
    st.textContent = s.link ? s.state : "AEB SIN RESPUESTA";
  } else if (s) {
    st.className = "OFF";
    st.textContent = (s.dist_m <= 0) ? "COLISION" :
                     (s.speed_kmh === 0) ? "DETENIDO a " + s.dist_m + " m" : "SIN DATOS";
  } else {
    st.className = "OFF";
    st.textContent = "---";
  }

  if (s) {
    $("speed").textContent = s.speed_kmh;
    $("dist").textContent = s.dist_m;
    $("distbar").style.width = Math.max(0, Math.min(100, s.dist_m / START_DIST_M * 100)) + "%";
    $("ttc").textContent = fmt(s.ttc_s);
    $("lat").textContent = (s.link && s.speed_kmh > 0) ? s.lat_us : "-";

  }
  $("p50").textContent = fmt(d.p50);
  $("p99").textContent = fmt(d.p99);
  $("max").textContent = fmt(d.max);
  $("pk").textContent = d.packets;
  $("bad").textContent = d.bad;
  drawChart(d.lat);

  const ul = $("events");
  ul.replaceChildren();
  d.events.forEach(e => {
    const li = document.createElement("li");
    li.className = e.kind;
    li.textContent = e.time + "  " + e.text;
    ul.appendChild(li);
  });
}

new EventSource("/events").onmessage = ev => render(JSON.parse(ev.data));
</script></body></html>
"""

def main():
    ap = argparse.ArgumentParser(description="ChaosBrake dashboard")
    ap.add_argument("--udp-host", default="0.0.0.0")
    ap.add_argument("--udp-port", type=int, default=5005)
    ap.add_argument("--http-port", type=int, default=8080)
    args = ap.parse_args()

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        sock.bind((args.udp_host, args.udp_port))
    except OSError as e:
        sys.exit("No se pudo abrir UDP %s:%d (%s). Hay otro receptor abierto?"
                 % (args.udp_host, args.udp_port, e))

    tel = Telemetry()
    threading.Thread(target=udp_loop, args=(sock, tel), daemon=True).start()

    Handler.tel = tel
    srv = ThreadingHTTPServer(("127.0.0.1", args.http_port), Handler)
    print("Telemetria UDP en %s:%d" % (args.udp_host, args.udp_port))
    print("Abre http://127.0.0.1:%d en el navegador (Ctrl+C para salir)" % args.http_port)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass

if __name__ == "__main__":
    main()
