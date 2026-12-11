// ChaosBrake dashboard client.
// Top: an ADAS-style road scene of the vehicle and the obstacle.
// Bottom: a timeline of the current run as seen from QNX (state, speed, distance,
// lost readings, injected faults and recoveries).
// Data arrives from /events (Server-Sent Events). Text is set with textContent only.
"use strict";

const START_DIST_M = 80;        // must match START_DISTANCE_MM in sim/main.c
const MAX_SPEED_KMH = 60;       // timeline speed axis
const MAX_DIST_AXIS_M = 90;     // timeline distance axis

const COLORS = {
  bg: "#0e1319", ground: "#10161d", road: "#18202a", edge: "#3b4654", lane: "#55616f",
  text: "#e8edf2", dim: "#8593a3", faint: "#3b4654", grid: "#1d2630", accent: "#22d3ee",
  clear: "#34d399", warn: "#fbbf24", brake: "#ff453a", fault: "#c4a1ff",
};
const STATE_COLOR = { 0: COLORS.clear, 1: COLORS.warn, 2: COLORS.brake, 3: COLORS.fault };
const SIGNALS = { 6: "SIGABRT", 9: "SIGKILL", 11: "SIGSEGV", 15: "SIGTERM" };

const $ = (id) => document.getElementById(id);
const dash = "—";
const fmt = (v, digits) => (v === null || v === undefined) ? dash
  : (digits === undefined ? String(v) : Number(v).toFixed(digits));
const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));

// Resizes a canvas to its CSS size and device pixel ratio; returns the context and size.
function fit(canvas) {
  const dpr = window.devicePixelRatio || 1;
  const w = canvas.clientWidth, h = canvas.clientHeight;
  if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
    canvas.width = Math.round(w * dpr);
    canvas.height = Math.round(h * dpr);
  }
  const g = canvas.getContext("2d");
  g.setTransform(dpr, 0, 0, dpr, 0, 0);
  g.clearRect(0, 0, w, h);
  return { g, w, h };
}

/* ------------------------------------------------------------------ state */

// Returns [css class, label, subtitle] for the current snapshot.
function stateFor(d) {
  const s = d.sample;
  if (!s) return ["OFF", "STANDBY", "Waiting for telemetry from the QNX target"];
  if (d.online) {
    if (!s.link) return ["NOLINK", "AEB NOT RESPONDING", "Sensor readings lost · Guardian restarting the AEB"];
    switch (s.state) {
      case "CLEAR": return ["CLEAR", "CLEAR", "No collision risk"];
      case "WARN":  return ["WARN", "COLLISION WARNING", "Time to collision below 2.5 s"];
      case "BRAKE": return ["BRAKE", "EMERGENCY BRAKING", "Brake held until standstill"];
      case "FAULT": return ["FAULT", "SENSOR FAULT", "Sensor data not reliable"];
      default:      return ["OFF", s.state, ""];
    }
  }
  if (s.dist_m <= 0) return ["COLLISION", "COLLISION", "The vehicle reached the obstacle"];
  if (s.speed_kmh === 0) return ["STOPPED", "STANDSTILL", s.dist_m.toFixed(2) + " m from the obstacle"];
  return ["OFF", "NO SIGNAL", "Telemetry stopped"];
}

/* ------------------------------------------------------------------ scene */

const view = { dist: START_DIST_M, target: START_DIST_M, cls: "OFF", braking: false };

function sceneColor(cls) {
  switch (cls) {
    case "CLEAR": return COLORS.clear;
    case "WARN": return COLORS.warn;
    case "BRAKE": case "COLLISION": return COLORS.brake;
    case "FAULT": return COLORS.fault;
    default: return COLORS.dim;
  }
}

function drawScene() {
  const { g, w, h } = fit($("scene-canvas"));
  const cx = w / 2;
  const horizon = Math.round(h * 0.40);
  const frontY = h - 104;                  // screen line of the ego car's front
  const ZR = 10;                           // perspective depth constant (m)
  const ROAD_HALF_M = 5.25;                // three 3.5 m lanes
  const roadHalfAtFront = Math.min(w * 0.30, 420);
  const k = roadHalfAtFront / (frontY - horizon);

  const yAt = (z) => horizon + (frontY - horizon) * ZR / (z + ZR);
  const ppm = (y) => k * (y - horizon) / ROAD_HALF_M;      // pixels per metre at row y
  const zBottom = ZR * (frontY - horizon) / (h - horizon) - ZR;

  // ground and road
  g.fillStyle = COLORS.bg;
  g.fillRect(0, 0, w, horizon);
  g.fillStyle = COLORS.ground;
  g.fillRect(0, horizon, w, h - horizon);
  g.fillStyle = COLORS.road;
  g.beginPath();
  g.moveTo(cx, horizon);
  g.lineTo(cx + k * (h - horizon), h);
  g.lineTo(cx - k * (h - horizon), h);
  g.closePath();
  g.fill();
  g.strokeStyle = COLORS.edge;
  g.lineWidth = 1;
  g.beginPath();
  g.moveTo(cx, horizon); g.lineTo(cx + k * (h - horizon), h);
  g.moveTo(cx, horizon); g.lineTo(cx - k * (h - horizon), h);
  g.stroke();
  g.strokeStyle = COLORS.faint;
  g.beginPath(); g.moveTo(0, horizon + 0.5); g.lineTo(w, horizon + 0.5); g.stroke();

  // ego-lane corridor up to the obstacle, coloured by AEB state
  const dist = clamp(view.dist, 0, START_DIST_M);
  const corridor = sceneColor(view.cls);
  const y1 = yAt(dist);
  const quad = (za, zb, halfM) => {
    const ya = yAt(za), yb = yAt(zb);
    g.beginPath();
    g.moveTo(cx - halfM * ppm(ya), ya); g.lineTo(cx + halfM * ppm(ya), ya);
    g.lineTo(cx + halfM * ppm(yb), yb); g.lineTo(cx - halfM * ppm(yb), yb);
    g.closePath();
  };
  if (view.cls !== "OFF" && dist > 0) {
    g.globalAlpha = 0.16;
    g.fillStyle = corridor;
    quad(0, dist, 1.6);
    g.fill();
    g.globalAlpha = 1;
    g.strokeStyle = corridor;
    g.lineWidth = 2;
    g.beginPath();
    g.moveTo(cx - 1.6 * ppm(y1), y1); g.lineTo(cx + 1.6 * ppm(y1), y1);
    g.stroke();
  }

  // lane dividers, moving with the distance travelled
  const travelled = START_DIST_M - dist;
  const PERIOD = 9, DASH = 3;
  const phase = travelled % PERIOD;
  g.fillStyle = COLORS.lane;
  for (const xm of [-1.75, 1.75]) {
    for (let z = -phase - PERIOD; z < 140; z += PERIOD) {
      const za = Math.max(z, zBottom), zb = z + DASH;
      if (zb <= zBottom) continue;
      const ya = yAt(za), yb = yAt(zb);
      g.beginPath();
      g.moveTo(cx + (xm - 0.07) * ppm(ya), ya); g.lineTo(cx + (xm + 0.07) * ppm(ya), ya);
      g.lineTo(cx + (xm + 0.07) * ppm(yb), yb); g.lineTo(cx + (xm - 0.07) * ppm(yb), yb);
      g.closePath();
      g.fill();
    }
  }

  // distance markers along the road edge (fixed to the road, so they approach)
  g.font = "10px Helvetica Neue, Helvetica, Arial, sans-serif";
  g.fillStyle = COLORS.dim;
  g.textAlign = "right";
  for (let m = 10; m <= 70; m += 10) {      // m = metres before the obstacle
    const z = dist - m;
    if (z < 0.5) continue;
    const y = yAt(z);
    g.fillRect(cx - ROAD_HALF_M * ppm(y) - 8, Math.round(y), 6, 1);
    g.fillText(m + " m", cx - ROAD_HALF_M * ppm(y) - 12, y + 3);
  }
  g.textAlign = "left";

  // obstacle: a 2 m wide striped barrier
  {
    const y = yAt(dist), p = ppm(y);
    const bw = 2.0 * p, bh = 1.1 * p, x = cx - bw / 2, top = y - bh;
    g.save();
    g.beginPath(); g.rect(x, top, bw, bh); g.clip();
    g.fillStyle = "#1b1f24";
    g.fillRect(x, top, bw, bh);
    g.fillStyle = COLORS.warn;
    const stripe = Math.max(3, bh * 0.45);
    for (let sx = x - bh; sx < x + bw + bh; sx += stripe * 2) {
      g.beginPath();
      g.moveTo(sx, y); g.lineTo(sx + stripe, y); g.lineTo(sx + stripe + bh, top); g.lineTo(sx + bh, top);
      g.closePath();
      g.fill();
    }
    g.restore();
    g.strokeStyle = COLORS.text;
    g.lineWidth = 1;
    g.strokeRect(Math.round(x) + 0.5, Math.round(top) + 0.5, Math.round(bw), Math.round(bh));
  }

  drawEgoCar(g, cx, h, Math.min(250, w * 0.2), view.braking);
}

// The ego vehicle seen from behind, standing on the bottom of the scene.
function drawEgoCar(g, cx, h, cw, braking) {
  const ch = cw * 0.46, base = h - 14, left = cx - cw / 2;

  g.fillStyle = "rgba(0,0,0,0.35)";                          // shadow
  g.fillRect(left - 6, base - 2, cw + 12, 8);
  g.fillStyle = "#07090c";                                   // tyres
  g.fillRect(left + cw * 0.06, base - 10, cw * 0.15, 12);
  g.fillRect(left + cw * 0.79, base - 10, cw * 0.15, 12);

  g.fillStyle = "#aeb8c3";                                   // cabin
  g.beginPath();
  g.moveTo(left + cw * 0.12, base - ch * 0.60);
  g.lineTo(left + cw * 0.24, base - ch);
  g.lineTo(left + cw * 0.76, base - ch);
  g.lineTo(left + cw * 0.88, base - ch * 0.60);
  g.closePath();
  g.fill();
  g.fillStyle = "#16202b";                                   // rear window
  g.beginPath();
  g.moveTo(left + cw * 0.19, base - ch * 0.64);
  g.lineTo(left + cw * 0.28, base - ch * 0.93);
  g.lineTo(left + cw * 0.72, base - ch * 0.93);
  g.lineTo(left + cw * 0.81, base - ch * 0.64);
  g.closePath();
  g.fill();

  g.fillStyle = "#d3dbe3";                                   // body
  g.fillRect(left, base - ch * 0.62, cw, ch * 0.50);
  g.fillStyle = "#28323d";                                   // bumper
  g.fillRect(left + 2, base - ch * 0.16, cw - 4, ch * 0.12);
  g.fillStyle = "#1b232c";                                   // number plate
  g.fillRect(cx - cw * 0.12, base - ch * 0.40, cw * 0.24, ch * 0.13);

  const lamp = braking ? COLORS.brake : "#5b2422";           // tail / brake lights
  g.fillStyle = lamp;
  g.fillRect(left + cw * 0.03, base - ch * 0.56, cw * 0.20, ch * 0.10);
  g.fillRect(left + cw * 0.77, base - ch * 0.56, cw * 0.20, ch * 0.10);
  if (braking) g.fillRect(cx - cw * 0.10, base - ch * 0.98, cw * 0.20, ch * 0.03);
}

function animate() {
  const diff = view.target - view.dist;
  view.dist = Math.abs(diff) > 15 ? view.target : view.dist + diff * 0.25;   // snap on a new run
  drawScene();
  requestAnimationFrame(animate);
}

/* --------------------------------------------------------------- timeline */

function drawTimeline(d) {
  const { g, w, h } = fit($("timeline"));
  const L = 46, R = 40, STRIP = 8, T = 40, B = h - 22;
  const hist = d.run && d.run.history ? d.run.history : [];
  const lastT = hist.length ? hist[hist.length - 1][0] : 0;
  const span = Math.max(6, Math.ceil(lastT + 0.5));
  const x = (t) => L + (t / span) * (w - L - R);
  const ySpeed = (v) => B - (v / MAX_SPEED_KMH) * (B - T);
  const yDist = (v) => B - (v / MAX_DIST_AXIS_M) * (B - T);

  g.font = "10px Helvetica Neue, Helvetica, Arial, sans-serif";
  g.lineWidth = 1;

  // grid and axes: speed on the left (km/h), distance on the right (m)
  for (let i = 0; i <= 3; i++) {
    const y = Math.round(B - i * (B - T) / 3) + 0.5;
    g.strokeStyle = COLORS.grid;
    g.beginPath(); g.moveTo(L, y); g.lineTo(w - R, y); g.stroke();
    g.fillStyle = COLORS.accent;
    g.textAlign = "right";
    g.fillText(String(i * MAX_SPEED_KMH / 3), L - 8, y + 3);
    g.fillStyle = COLORS.dim;
    g.textAlign = "left";
    g.fillText(String(i * MAX_DIST_AXIS_M / 3), w - R + 8, y + 3);
  }
  g.fillStyle = COLORS.accent; g.textAlign = "right"; g.fillText("km/h", L - 8, T - 8);
  g.fillStyle = COLORS.dim; g.textAlign = "left"; g.fillText("m", w - R + 8, T - 8);
  g.textAlign = "center";
  for (let s = 0; s <= span; s++) {
    g.fillStyle = COLORS.dim;
    g.fillText(s + " s", x(s), h - 6);
  }
  g.textAlign = "left";

  if (!hist.length) {
    g.fillStyle = COLORS.faint;
    g.fillText("NO RUN YET", L + 10, (T + B) / 2);
    return;
  }

  // state strip and lost-reading bands
  for (let i = 0; i < hist.length; i++) {
    const p = hist[i];
    const t2 = i + 1 < hist.length ? hist[i + 1][0] : p[0] + 0.02;
    const xa = x(p[0]), xb = Math.max(x(t2), xa + 1);
    g.fillStyle = p[4] ? (STATE_COLOR[p[3]] || COLORS.faint) : COLORS.faint;
    g.fillRect(xa, 0, xb - xa, STRIP);
    if (!p[4]) {
      g.fillStyle = "rgba(133,147,163,0.22)";
      g.fillRect(xa, T, xb - xa, B - T);
    }
  }

  // traces
  const trace = (idx, yFn, color, width) => {
    g.strokeStyle = color;
    g.lineWidth = width;
    g.beginPath();
    hist.forEach((p, i) => { if (i === 0) g.moveTo(x(p[0]), yFn(p[idx])); else g.lineTo(x(p[0]), yFn(p[idx])); });
    g.stroke();
  };
  trace(2, yDist, "rgba(232,237,242,0.85)", 1.25);
  trace(1, ySpeed, COLORS.accent, 1.75);
  g.lineWidth = 1;

  // first WARN and first BRAKE, from the history
  const firstOf = (state) => hist.find((p) => p[4] && p[3] === state);
  const marks = [];
  const warn = firstOf(1), brake = firstOf(2);
  if (warn) marks.push([warn[0], COLORS.warn, "WARN"]);
  if (brake) marks.push([brake[0], COLORS.brake, "BRAKE · " + brake[2].toFixed(1) + " m"]);
  marks.forEach(([t, color, text], i) => {
    const xm = Math.round(x(t)) + 0.5;
    g.strokeStyle = color;
    g.setLineDash([3, 3]);
    g.beginPath(); g.moveTo(xm, T); g.lineTo(xm, B); g.stroke();
    g.setLineDash([]);
    g.fillStyle = color;
    g.fillText(text, xm + 5, B - 8 - i * 14);
  });

  // injected faults: pair each death with the recovery that follows it
  const evs = (d.run && d.run.events) || [];
  evs.forEach((e, i) => {
    if (e.kind !== "aeb_died") return;
    const rec = evs.slice(i + 1).find((r) => r.kind === "aeb_recovered" && r.t - e.t < 1);
    const xm = Math.round(x(e.t)) + 0.5;
    g.strokeStyle = COLORS.brake;
    g.lineWidth = 2;
    g.beginPath(); g.moveTo(xm, STRIP + 4); g.lineTo(xm, B); g.stroke();
    g.lineWidth = 1;
    const text = (SIGNALS[e.value] || "signal " + e.value) +
      (rec ? "  ·  recovered in " + (rec.value / 1000).toFixed(2) + " ms" : "  ·  not recovered");
    const tw = g.measureText(text).width;
    const tx = xm + 6 + tw > w - R ? xm - 6 - tw : xm + 6;
    g.fillStyle = COLORS.text;
    g.fillText(text, tx, STRIP + 18);
  });
}

/* ------------------------------------------------------------ panels/text */

function renderHeader(d) {
  const link = $("link");
  if (d.online) { link.className = "link live"; $("link-text").textContent = "LIVE"; }
  else if (d.packets > 0) { link.className = "link idle"; $("link-text").textContent = "IDLE"; }
  else { link.className = "link"; $("link-text").textContent = "NO SIGNAL"; }
  $("run-id").textContent = d.run ? "RUN " + String(d.run.id).padStart(2, "0") : "RUN " + dash;
  $("pk").textContent = d.packets;
  $("bad").textContent = d.bad;
}

function renderHud(d, cls, label, sub) {
  const s = d.sample;
  $("speed").textContent = s ? fmt(s.speed_kmh, 0) : dash;
  $("dist").textContent = s ? fmt(s.dist_m, 1) : dash;
  $("state-label").className = "state-label state-" + cls;
  $("state-label").textContent = label;
  $("state-sub").textContent = sub;
}

function renderSpecs(d, cls) {
  const s = d.sample;
  const moving = !!(s && d.online && s.speed_kmh > 0);

  $("ttc").textContent = (moving && s.ttc_s !== null) ? fmt(s.ttc_s, 2) : dash;
  $("lat").textContent = (moving && s.link) ? s.lat_us : dash;
  $("p50").textContent = fmt(d.p50);
  $("max").textContent = fmt(d.max);
  $("p99").textContent = fmt(d.p99);

  const r = d.recovery || {};
  $("rec-median").textContent = r.p50_us ? (r.p50_us / 1000).toFixed(2) : dash;
  $("rec-note").textContent = r.count
    ? r.count + (r.count === 1 ? " restart" : " restarts") + " · worst " + (r.max_us / 1000).toFixed(2) + " ms"
    : "No restarts yet";

  // amber: readings were lost but the run was saved; red: the run ended in a collision
  const lost = $("lost");
  lost.textContent = d.run ? d.run.lost : dash;
  lost.className = !d.run || d.run.lost === 0 ? "" : (cls === "COLLISION" ? "bad" : "warn");
  $("samples").textContent = d.run ? d.run.samples : dash;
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
        detail = SIGNALS[e.value] || "signal " + e.value;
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
    ? run.elapsed_s.toFixed(1) + " s · " + run.faults + (run.faults === 1 ? " fault" : " faults") + " injected"
    : "";
}

/* ------------------------------------------------------------------- main */

let last = null;

function render(d) {
  last = d;
  const [cls, label, sub] = stateFor(d);
  const s = d.sample;
  view.target = s ? s.dist_m : START_DIST_M;
  view.cls = cls;
  view.braking = !!(s && d.online && s.link && s.state === "BRAKE");

  renderHeader(d);
  renderHud(d, cls, label, sub);
  renderSpecs(d, cls);
  drawTimeline(d);
  renderLog(d);
}

window.addEventListener("resize", () => { if (last) drawTimeline(last); });

const source = new EventSource("/events");
source.onmessage = (ev) => render(JSON.parse(ev.data));
source.onerror = () => {
  $("link").className = "link";
  $("link-text").textContent = "DASHBOARD OFFLINE";
};

requestAnimationFrame(animate);
