// ChaosBrake dashboard client.
// Receives snapshots from /events (Server-Sent Events) and renders them.
// All values are inserted with textContent, never innerHTML.
"use strict";

const START_DIST_M = 80;     // must match START_DISTANCE_MM in sim/main.c
const CAR_LEN_PX = 28;       // must match .car width in style.css

const $ = (id) => document.getElementById(id);
const dash = "—";
const fmt = (v, digits) => (v === null || v === undefined) ? dash
  : (digits === undefined ? String(v) : Number(v).toFixed(digits));
const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));

const SIGNALS = { 9: "SIGKILL", 15: "SIGTERM", 11: "SIGSEGV", 6: "SIGABRT" };

// [css class, label, subtitle]
function stateFor(d) {
  const s = d.sample;
  if (!s) {
    return ["OFF", "STANDBY", "Waiting for telemetry from the QNX target"];
  }
  if (d.online) {
    if (!s.link) {
      return ["NOLINK", "AEB NOT RESPONDING", "Sensor readings lost · Guardian restarting the AEB"];
    }
    switch (s.state) {
      case "CLEAR": return ["CLEAR", "CLEAR", "No collision risk"];
      case "WARN":  return ["WARN", "COLLISION WARNING", "Time to collision below 2.5 s"];
      case "BRAKE": return ["BRAKE", "EMERGENCY BRAKING", "Brake held until standstill"];
      case "FAULT": return ["FAULT", "SENSOR FAULT", "Sensor data not reliable"];
      default:      return ["OFF", s.state, ""];
    }
  }
  if (s.dist_m <= 0) {
    return ["COLLISION", "COLLISION", "The vehicle reached the obstacle"];
  }
  if (s.speed_kmh === 0) {
    return ["STOPPED", "STANDSTILL", s.dist_m.toFixed(2) + " m from the obstacle"];
  }
  return ["OFF", "NO SIGNAL", "Telemetry stopped"];
}

function renderState(d) {
  const [cls, label, sub] = stateFor(d);
  $("state-bar").className = "state-bar state-" + cls;
  $("state-label").className = "state-label state-" + cls;
  $("state-label").textContent = label;
  $("state-sub").textContent = sub;
}

function renderHeader(d) {
  const link = $("link-dot").parentElement;
  link.className = "link" + (d.online ? " live" : "");
  $("link-text").textContent = d.online ? "LIVE" : "NO SIGNAL";
  $("run-id").textContent = d.run ? "RUN " + String(d.run.id).padStart(2, "0") : "RUN " + dash;
  $("pk").textContent = d.packets;
  $("bad").textContent = d.bad;
}

function renderCluster(d) {
  const s = d.sample;
  $("speed").textContent = s ? fmt(s.speed_kmh, 0) : dash;
  $("dist").textContent = s ? fmt(s.dist_m, 1) : dash;
}

// Position along the track for a given distance to the obstacle (car front).
function trackFraction(distM) {
  return (1 - clamp(distM, 0, START_DIST_M) / START_DIST_M).toFixed(4);
}

function renderRoad(d) {
  const s = d.sample;
  const car = $("car");
  car.style.left = "calc((100% - " + CAR_LEN_PX + "px) * " +
    trackFraction(s ? s.dist_m : START_DIST_M) + ")";
  car.classList.toggle("braking", !!(s && d.online && s.link && s.state === "BRAKE"));

  const mark = $("brake-mark");
  const at = d.run ? d.run.brake_at_m : null;
  if (at === null || at === undefined) {
    mark.hidden = true;
  } else {
    mark.hidden = false;
    mark.style.left = "calc(" + CAR_LEN_PX + "px + (100% - " + CAR_LEN_PX + "px) * " +
      trackFraction(at) + ")";
    $("brake-label").textContent = "Brake " + at.toFixed(1) + " m";
  }
}

function renderSpecs(d) {
  const s = d.sample;
  const moving = !!(s && d.online && s.speed_kmh > 0);

  $("ttc").textContent = (moving && s.ttc_s !== null) ? fmt(s.ttc_s, 2) : dash;
  $("lat").textContent = (moving && s.link) ? s.lat_us : dash;
  $("p50").textContent = fmt(d.p50);
  $("max").textContent = fmt(d.max);
  $("p99").textContent = fmt(d.p99);

  const r = d.recovery || {};
  $("rec-median").textContent = r.p50_us ? (r.p50_us / 1000).toFixed(2) : dash;
  $("rec-worst").textContent = r.max_us ? (r.max_us / 1000).toFixed(2) : dash;
  $("rec-count").textContent = r.count || 0;

  const lost = $("lost");
  lost.textContent = d.run ? d.run.lost : dash;
  lost.className = d.run && d.run.lost > 0 ? "bad" : "";
  $("samples").textContent = d.run ? d.run.samples : dash;
}

function renderChart(d) {
  const canvas = $("chart");
  const dpr = window.devicePixelRatio || 1;
  const w = canvas.clientWidth, h = canvas.clientHeight;
  if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
    canvas.width = Math.round(w * dpr);
    canvas.height = Math.round(h * dpr);
  }
  const g = canvas.getContext("2d");
  g.setTransform(dpr, 0, 0, dpr, 0, 0);
  g.clearRect(0, 0, w, h);

  const lat = d.lat || [];
  const top = Math.ceil(Math.max(100, ...lat, d.p99 || 0) * 1.2 / 50) * 50;
  const left = 44, bottom = h - 6;
  const y = (v) => bottom - (v / top) * (bottom - 10);

  g.font = "10px Helvetica Neue, Helvetica, Arial, sans-serif";
  g.lineWidth = 1;
  for (let i = 0; i <= 4; i++) {
    const v = top * i / 4;
    g.strokeStyle = "#1c1c1c";
    g.beginPath(); g.moveTo(left, Math.round(y(v)) + 0.5); g.lineTo(w, Math.round(y(v)) + 0.5); g.stroke();
    g.fillStyle = "#8a8a8a";
    g.fillText(String(Math.round(v)), 0, y(v) + 3);
  }

  if (!lat.length) {
    g.fillStyle = "#4a4a4a";
    g.fillText("NO SAMPLES", left + 8, h / 2);
    return;
  }

  if (d.p99) {
    g.setLineDash([4, 4]);
    g.strokeStyle = "#8a8a8a";
    g.beginPath(); g.moveTo(left, y(d.p99)); g.lineTo(w, y(d.p99)); g.stroke();
    g.setLineDash([]);
  }

  const dx = (w - left) / Math.max(1, lat.length - 1);
  g.strokeStyle = "#f2f2f2";
  g.beginPath();
  lat.forEach((v, i) => {
    const px = left + i * dx;
    if (i === 0) g.moveTo(px, y(v)); else g.lineTo(px, y(v));
  });
  g.stroke();
}

function cell(text) {
  const td = document.createElement("td");
  td.textContent = text;
  return td;
}

function renderLog(d) {
  const body = $("events");
  body.replaceChildren();
  if (!d.events.length) {
    const tr = document.createElement("tr");
    tr.className = "empty";
    const td = cell("No faults recorded");
    td.colSpan = 3;
    tr.appendChild(td);
    body.appendChild(tr);
  } else {
    d.events.forEach((e) => {
      const tr = document.createElement("tr");
      tr.className = e.kind;
      let what = e.text, detail = "";
      if (e.kind === "aeb_died") {
        what = "AEB process terminated";
        detail = SIGNALS[e.value] || ("signal " + e.value);
      } else if (e.kind === "aeb_recovered") {
        what = "AEB restarted by Guardian";
        detail = (e.value / 1000).toFixed(2) + " ms";
      }
      tr.appendChild(cell(e.time));
      tr.appendChild(cell(what));
      tr.appendChild(cell(detail));
      body.appendChild(tr);
    });
  }

  const run = d.run;
  $("run-summary").textContent = run
    ? run.elapsed_s.toFixed(1) + " s · " + run.faults + " fault" + (run.faults === 1 ? "" : "s") + " injected"
    : "";
}

let last = null;

function render(d) {
  last = d;
  renderHeader(d);
  renderState(d);
  renderCluster(d);
  renderRoad(d);
  renderSpecs(d);
  renderChart(d);
  renderLog(d);
}

window.addEventListener("resize", () => { if (last) renderChart(last); });

const source = new EventSource("/events");
source.onmessage = (ev) => render(JSON.parse(ev.data));
source.onerror = () => {
  $("link-dot").parentElement.className = "link";
  $("link-text").textContent = "DASHBOARD OFFLINE";
};
