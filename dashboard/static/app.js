// ChaosBrake dashboard client.
// Receives snapshots from /events (Server-Sent Events) and renders them.
// All values are inserted with textContent, never innerHTML.
"use strict";

const START_DIST_M = 80;     // must match START_DISTANCE_MM in sim/main.c
const MAX_SPEED_KMH = 60;    // gauge full scale
const TTC_SCALE_S = 5;       // TTC bar full scale

const $ = (id) => document.getElementById(id);
const fmt = (v, digits) => (v === null || v === undefined) ? "—"
  : (digits === undefined ? String(v) : Number(v).toFixed(digits));
const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));

const SUBTITLES = {
  CLEAR: "No collision risk",
  WARN: "Forward collision warning",
  BRAKE: "Emergency braking",
  FAULT: "Sensor fault: data not reliable",
};

function bannerFor(d) {
  const s = d.sample;
  if (!s) {
    return ["OFF", "WAITING FOR DATA", "Start a run on the QNX target"];
  }
  if (d.online) {
    if (!s.link) {
      return ["NOLINK", "AEB NOT RESPONDING", "Sensor readings are being lost"];
    }
    return [s.state, s.state, SUBTITLES[s.state] || ""];
  }
  if (s.dist_m <= 0) {
    return ["COLLISION", "COLLISION", "The vehicle reached the obstacle"];
  }
  if (s.speed_kmh === 0) {
    return ["STOPPED", "STOPPED", s.dist_m.toFixed(2) + " m from the obstacle"];
  }
  return ["OFF", "NO DATA", "Telemetry stopped"];
}

function renderBanner(d) {
  const [cls, title, sub] = bannerFor(d);
  $("banner").className = "banner state-" + cls;
  $("banner-state").textContent = title;
  $("banner-sub").textContent = sub;
}

// Maps a distance to the obstacle to a CSS "left" value for the car's front:
// 80 m -> left end of the road (after the car length), 0 m -> obstacle face.
function roadLeft(distM) {
  const f = 1 - clamp(distM, 0, START_DIST_M) / START_DIST_M;
  return "calc(54px + (100% - 74px) * " + f.toFixed(4) + ")";
}

function renderRoad(d) {
  const s = d.sample;
  const car = $("car");
  car.style.left = roadLeft(s ? s.dist_m : START_DIST_M);
  car.classList.toggle("braking", !!(s && d.online && s.link && s.state === "BRAKE"));

  const marker = $("brake-marker");
  const brakeAt = d.run ? d.run.brake_at_m : null;
  if (brakeAt === null || brakeAt === undefined) {
    marker.hidden = true;
  } else {
    marker.hidden = false;
    marker.style.left = roadLeft(brakeAt);
    $("brake-marker-label").textContent = "brake at " + brakeAt.toFixed(1) + " m";
  }
}

function renderMetrics(d) {
  const s = d.sample;
  const moving = !!(s && d.online && s.speed_kmh > 0);

  $("speed").textContent = s ? fmt(s.speed_kmh, 0) : "—";
  const speedPct = s ? clamp(s.speed_kmh / MAX_SPEED_KMH * 100, 0, 100) : 0;
  $("speed-arc").style.strokeDasharray = speedPct.toFixed(1) + " 100";

  $("dist").textContent = s ? fmt(s.dist_m, 2) : "—";
  const brakeAt = d.run ? d.run.brake_at_m : null;
  $("brake-at").textContent = (brakeAt === null || brakeAt === undefined)
    ? "Braking not started" : "Braking started at " + brakeAt.toFixed(1) + " m";

  const ttc = s ? s.ttc_s : null;
  $("ttc").textContent = (ttc === null || ttc === undefined || !moving) ? "—" : fmt(ttc, 2);
  const fill = $("ttc-fill");
  fill.style.width = (moving && ttc !== null ? clamp(ttc / TTC_SCALE_S * 100, 0, 100) : 0) + "%";
  fill.style.background = !s ? "var(--muted)"
    : s.state === "BRAKE" ? "var(--brake)"
    : s.state === "WARN" ? "var(--warn)" : "var(--clear)";

  $("lat").textContent = (s && s.link && moving) ? s.lat_us : "—";
  $("p50").textContent = fmt(d.p50);
  $("p99").textContent = fmt(d.p99);
  $("max").textContent = fmt(d.max);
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
  const top = Math.max(100, ...lat, d.p99 || 0) * 1.15;
  const y = (v) => h - 18 - (v / top) * (h - 30);

  // grid lines
  g.strokeStyle = "#252d3c";
  g.fillStyle = "#8892a6";
  g.font = "11px ui-monospace, monospace";
  g.lineWidth = 1;
  [0, top / 2, top].forEach((v) => {
    g.beginPath(); g.moveTo(40, y(v)); g.lineTo(w, y(v)); g.stroke();
    g.fillText(Math.round(v) + " µs", 0, y(v) + 4);
  });

  if (!lat.length) {
    g.fillText("waiting for samples…", 48, h / 2);
    return;
  }

  // p99 line
  if (d.p99) {
    g.setLineDash([5, 5]);
    g.strokeStyle = "#f59e0b";
    g.beginPath(); g.moveTo(40, y(d.p99)); g.lineTo(w, y(d.p99)); g.stroke();
    g.setLineDash([]);
    g.fillStyle = "#f59e0b";
    g.fillText("p99 " + d.p99 + " µs", w - 90, y(d.p99) - 5);
  }

  // samples
  const x0 = 42, dx = (w - x0) / Math.max(1, lat.length - 1);
  const grad = g.createLinearGradient(0, 0, 0, h);
  grad.addColorStop(0, "rgba(56,189,248,0.35)");
  grad.addColorStop(1, "rgba(56,189,248,0)");
  g.beginPath();
  lat.forEach((v, i) => { const px = x0 + i * dx; if (i === 0) g.moveTo(px, y(v)); else g.lineTo(px, y(v)); });
  g.strokeStyle = "#38bdf8";
  g.lineWidth = 1.5;
  g.stroke();
  g.lineTo(x0 + (lat.length - 1) * dx, y(0));
  g.lineTo(x0, y(0));
  g.closePath();
  g.fillStyle = grad;
  g.fill();
}

function renderGuardian(d) {
  const r = d.recovery || {};
  $("rec-count").textContent = r.count || 0;
  $("rec-p50").textContent = r.p50_us ? (r.p50_us / 1000).toFixed(2) : "—";
  $("rec-max").textContent = r.max_us ? (r.max_us / 1000).toFixed(2) : "—";

  const ul = $("events");
  ul.replaceChildren();
  if (!d.events.length) {
    const li = document.createElement("li");
    li.className = "empty";
    li.textContent = "No faults yet";
    ul.appendChild(li);
    return;
  }
  d.events.forEach((e) => {
    const li = document.createElement("li");
    li.className = e.kind;
    li.textContent = e.time + "  " + e.text;
    ul.appendChild(li);
  });
}

function renderRun(d) {
  const run = d.run;
  $("run-id").textContent = run ? "Run #" + run.id : "Run —";
  $("run-elapsed").textContent = run ? run.elapsed_s.toFixed(1) + " s" : "—";
  $("run-samples").textContent = run ? run.samples : "—";
  const lost = $("run-lost");
  lost.textContent = run ? run.lost : "—";
  lost.className = run && run.lost > 0 ? "bad" : "";
  $("run-faults").textContent = run ? run.faults : "—";
  $("run-brake").textContent = run && run.brake_at_m !== null ? run.brake_at_m.toFixed(1) + " m" : "—";
}

function renderLink(d) {
  $("link-pill").className = "pill " + (d.online ? "pill-live" : "pill-off");
  $("link-text").textContent = d.online ? "Live" : "No data";
  $("pk").textContent = d.packets;
  $("bad").textContent = d.bad;
}

let last = null;

function render(d) {
  last = d;
  renderLink(d);
  renderBanner(d);
  renderRoad(d);
  renderMetrics(d);
  renderChart(d);
  renderGuardian(d);
  renderRun(d);
}

window.addEventListener("resize", () => { if (last) renderChart(last); });

const source = new EventSource("/events");
source.onmessage = (ev) => render(JSON.parse(ev.data));
source.onerror = () => {
  $("link-pill").className = "pill pill-off";
  $("link-text").textContent = "Dashboard offline";
};
