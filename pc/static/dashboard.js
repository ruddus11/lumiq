"use strict";
// 서버가 보내는 상태(/api/stream)를 그리기만 한다. 집계는 서버가 한다.
const SLOTS = 6;
const $ = (id) => document.getElementById(id);
// 색은 dashboard.css :root 변수에서 읽는다(값을 두 곳에 두지 않는다).
const cssVar = (name) => getComputedStyle(document.documentElement).getPropertyValue(name).trim();
const STAGE_FILL = { 1: "--fill-1", 2: "--fill-2", 3: "--stage-3" };
let last = null;
let armTimer = null;

function fmtClock(sec) {
  sec = Math.max(0, Math.floor(sec));
  const h = Math.floor(sec / 3600), m = Math.floor((sec % 3600) / 60), s = sec % 60;
  const p = (n) => String(n).padStart(2, "0");
  return h ? `${h}:${p(m)}:${p(s)}` : `${p(m)}:${p(s)}`;
}
function fmtAge(sec) {
  // 숫자만 모노, 단위는 본문 서체(모노에 한글이 없어 간격이 벌어지는 것을 피함)
  if (sec == null) return "없음";
  const n = (v) => `<b class="mono">${Math.floor(v)}</b>`;
  if (sec < 60) return `${n(sec)}초 전`;
  if (sec < 3600) return `${n(sec / 60)}분 전`;
  return `${n(sec / 3600)}시간 전`;
}

function buildStatic() {
  for (let k = 1; k <= 3; k++) {
    const box = $("cells" + k);
    for (let i = 0; i < SLOTS; i++) box.appendChild(document.createElement("span"));
  }
  const dv = $("devices");
  for (let i = 1; i <= SLOTS; i++) {
    const d = document.createElement("div");
    d.className = "dev";
    d.id = "dev" + i;
    d.innerHTML =
      `<div class="row"><span class="name">${i}번</span>` +
      `<span class="st"><span class="dot"></span><span class="stt"></span></span></div>` +
      `<div class="vwrap"></div><div class="age"></div>`;
    dv.appendChild(d);
  }
}

function renderLink(s) {
  const dot = $("linkDot");
  let text = "", cls = "dot";
  if (s.link === "sim") { text = "시뮬레이션"; cls += " sim"; }
  else if (s.link === "up") { text = "교탁 연결됨"; cls += " on"; }
  else { text = "교탁 연결 안 됨"; cls += " err"; }
  dot.className = cls;
  $("linkText").textContent = text;
  const note = $("note");
  note.className = "note";
  if (s.link === "down") {
    note.className = "note err";
    note.textContent = `${s.port || "시리얼 포트"}에 연결되지 않았습니다. 2초마다 다시 시도합니다.`;
  } else if (s.mode === "serial") {
    note.textContent = "초기화는 화면과 기록 라운드만 지웁니다. 교탁 장치 버튼은 따로 눌러야 합니다.";
  } else {
    note.textContent = "가짜 강의 데이터입니다. 실제 학생 응답이 아닙니다.";
  }
}

function renderBoard(s) {
  s.counts.forEach((n, i) => {
    const k = i + 1;
    $("n" + k).textContent = n;
    document.querySelector(`.stage[data-stage="${k}"]`).classList.toggle("zero", n === 0);
    $("of" + k).textContent = s.connected ? `연결 ${s.connected}명 중` : "연결 정보 없음";
    [...$("cells" + k).children].forEach((c, j) => {
      c.className = "cell" + (j < n ? " fill" : j < s.connected ? "" : " gone");
    });
  });
  const st = $("status");
  st.dataset.level = s.level;
  $("levelLabel").textContent = s.level_label;
  $("unpressed").textContent = s.connected ? `누르지 않음 ${s.unpressed}명` : "";
}

function renderDevices(s) {
  s.devices.forEach((d) => {
    const el = $("dev" + d.slot);
    el.dataset.state = d.state;
    el.classList.toggle("lowv", d.low);
    el.querySelector(".dot").className = "dot" + (d.state === "online" ? " on" : "");
    el.querySelector(".stt").textContent =
      d.state === "online" ? "온라인" : d.state === "offline" ? "끊김" : "수신 없음";
    let v;
    if (d.state === "none") v = `<span class="v none">-</span>`;
    else if (d.vcap_mv == null) v = `<span class="v none">전압 없음</span>`;
    else {
      v = `<span class="v">${(d.vcap_mv / 1000).toFixed(2)} V</span>` +
        (d.low ? ` <span class="low">낮음</span>` : "") +
        `<div class="bar"><i style="width:${Math.round(d.vcap_pct * 100)}%"></i></div>`;
    }
    el.querySelector(".vwrap").innerHTML = v;
    el.querySelector(".age").innerHTML =
      d.age == null ? "마지막 수신 없음" : `마지막 수신 ${fmtAge(d.age)}`;
  });
}

function svg(tag, attrs, text) {
  const e = document.createElementNS("http://www.w3.org/2000/svg", tag);
  for (const k in attrs) e.setAttribute(k, attrs[k]);
  if (text != null) e.textContent = text;
  return e;
}

function renderChart(s) {
  const el = $("chart");
  const W = el.clientWidth, H = el.clientHeight;
  el.setAttribute("viewBox", `0 0 ${W} ${H}`);
  el.replaceChildren();
  if (W < 50 || H < 50) return;
  const fs = parseFloat(getComputedStyle(document.documentElement).fontSize);
  const m = { l: fs * 2.4, r: fs * 1.2, t: fs * 1.9, b: fs * 1.7 };
  const pw = W - m.l - m.r, ph = H - m.t - m.b;
  const tmax = Math.max(s.now, 300);
  const X = (t) => m.l + (t / tmax) * pw;
  const Y = (v) => m.t + ph - (v / SLOTS) * ph;

  // 격자와 y축 (명)
  for (let v = 0; v <= SLOTS; v++) {
    el.appendChild(svg("line", { x1: m.l, x2: m.l + pw, y1: Y(v), y2: Y(v), stroke: cssVar("--hairline"), "stroke-width": 1 }));
    if (v % 2 === 0) el.appendChild(svg("text", { x: m.l - 8, y: Y(v) + fs * 0.35, "text-anchor": "end", class: "mono" }, v));
  }
  // x축 (분)
  const steps = [60, 120, 300, 600, 900, 1800, 3600];
  const step = steps.find((x) => tmax / x <= 10) || 7200;
  for (let t = 0; t <= tmax; t += step) {
    el.appendChild(svg("text", { x: X(t), y: H - fs * 0.35, "text-anchor": t === 0 ? "start" : "middle", class: "mono" },
      t === 0 ? "0분" : Math.round(t / 60) + "분"));
  }

  // 누적 계단 면: 아래부터 3단계, 2단계, 1단계
  const pts = [[0, [0, 0, 0]]];
  s.timeline.forEach((p) => pts.push([p.t, p.c]));
  const verts = [];
  pts.forEach(([t, c], i) => {
    if (i > 0) verts.push([t, pts[i - 1][1]]);
    verts.push([t, c]);
  });
  verts.push([s.now, pts[pts.length - 1][1]]);
  const order = [3, 2, 1];
  const base = (c, upTo) => order.slice(0, upTo).reduce((a, k) => a + c[k - 1], 0);
  order.forEach((k, idx) => {
    const top = verts.map(([t, c]) => `${X(t).toFixed(1)},${Y(base(c, idx + 1)).toFixed(1)}`);
    const bot = verts.slice().reverse().map(([t, c]) => `${X(t).toFixed(1)},${Y(base(c, idx)).toFixed(1)}`);
    el.appendChild(svg("polygon", { points: top.concat(bot).join(" "), fill: cssVar(STAGE_FILL[k]),
      stroke: cssVar("--surface"), "stroke-width": 1.5, "stroke-linejoin": "round" }));
  });

  // 초기화 시각
  s.resets.forEach((t) => {
    el.appendChild(svg("line", { x1: X(t), x2: X(t), y1: m.t - 6, y2: m.t + ph, stroke: cssVar("--ink-muted"),
      "stroke-width": 1, "stroke-dasharray": "3 4" }));
  });
  // 슬라이드 번호 (겹치면 건너뜀)
  let lastX = -1e9;
  s.slide_marks.forEach((mk) => {
    const x = X(mk.t);
    if (x - lastX < fs * 1.6) return;
    lastX = x;
    el.appendChild(svg("text", { x: x + 4, y: m.t - fs * 0.55, class: "slide-n" }, mk.slide));
  });
  // 현재 시각
  el.appendChild(svg("line", { x1: X(s.now), x2: X(s.now), y1: m.t, y2: m.t + ph, stroke: cssVar("--accent"), "stroke-width": 2 }));
  if (!s.timeline.length) {
    el.appendChild(svg("text", { x: m.l + pw / 2, y: m.t + ph / 2, "text-anchor": "middle" }, "아직 응답 없음"));
  }
  $("slideCap").textContent = s.slide_marks.length ? "위쪽 숫자: 슬라이드 번호" : "슬라이드 번호 없음 (Windows + PowerPoint에서만 기록)";
}

function render(s) {
  last = s;
  renderLink(s);
  renderBoard(s);
  renderDevices(s);
  renderChart(s);
  $("rx").innerHTML = fmtAge(s.last_rx_age);
  $("elapsed").textContent = fmtClock(s.now);
  const sl = $("slideNow");
  sl.hidden = s.slide == null;
  if (s.slide != null) $("slideNum").textContent = s.slide;
}

function connect() {
  const es = new EventSource("/api/stream");
  es.onmessage = (e) => render(JSON.parse(e.data));
  es.onerror = () => {
    $("linkText").textContent = "대시보드 서버 연결 끊김";
    $("linkDot").className = "dot err";
  };
}

function setupReset() {
  const b = $("reset");
  b.addEventListener("click", async () => {
    if (!b.classList.contains("armed")) {
      b.classList.add("armed");
      b.textContent = "한 번 더 누르면 초기화";
      armTimer = setTimeout(disarm, 4000);
      return;
    }
    disarm();
    const r = await fetch("/api/reset", { method: "POST" });
    if (r.ok) render(await r.json());
  });
  function disarm() {
    clearTimeout(armTimer);
    b.classList.remove("armed");
    b.textContent = "초기화";
  }
}

buildStatic();
setupReset();
fetch("/api/state").then((r) => r.json()).then(render).catch(() => {});
connect();
window.addEventListener("resize", () => last && renderChart(last));
