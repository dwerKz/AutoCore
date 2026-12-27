(() => {
  const ECU_NAMES = ["ECU_ENGINE", "ECU_TCU", "ECU_ABS", "ECU_DASHBOARD", "ECU_GATEWAY", "ECU_SECURITY"];
  const GEAR_MAP = { 0: "P", 1: "R", 2: "N", 3: "1", 4: "2", 5: "3", 6: "4", 7: "5", 8: "6", 15: "INV" };
  const MODE_MAP = { 0: "P", 1: "R", 2: "N", 3: "D", 4: "M", 5: "LIMP" };

  const histSpeed = [];
  const histRpm = [];
  const MAX_PTS = 80;

  const $ = (id) => document.getElementById(id);

  async function postJson(url, body) {
    try {
      const res = await fetch(url, {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: body ? JSON.stringify(body) : "{}",
      });
      if (!res.ok) {
        const txt = await res.text();
        console.warn("API error", url, res.status, txt);
      }
    } catch (e) {
      console.warn("Request failed", url, e);
    }
  }

  async function loadScenarios() {
    try {
      const res = await fetch("/api/scenarios");
      const data = await res.json();
      const sel = $("sel-scenario");
      sel.innerHTML = "";
      (data.scenarios || []).forEach((s) => {
        const opt = document.createElement("option");
        opt.value = s;
        opt.textContent = s;
        sel.appendChild(opt);
      });
    } catch (e) {
      console.warn("Could not load scenarios", e);
    }
  }

  function drawChart() {
    const canvas = $("telemetry-chart");
    const ctx = canvas.getContext("2d");
    const w = canvas.width;
    const h = canvas.height;
    ctx.clearRect(0, 0, w, h);

    ctx.strokeStyle = "#222933";
    ctx.lineWidth = 1;
    for (let i = 1; i < 4; i++) {
      const y = (h * i) / 4;
      ctx.beginPath();
      ctx.moveTo(0, y);
      ctx.lineTo(w, y);
      ctx.stroke();
    }

    const plot = (arr, maxVal, color) => {
      if (arr.length < 2) return;
      ctx.strokeStyle = color;
      ctx.lineWidth = 2;
      ctx.beginPath();
      arr.forEach((v, i) => {
        const x = (i / (MAX_PTS - 1)) * w;
        const y = h - 10 - (Math.min(Math.max(v, 0), maxVal) / maxVal) * (h - 20);
        if (i === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      });
      ctx.stroke();
    };

    plot(histSpeed, 180, "#58a6ff");
    plot(histRpm, 8000, "#3fb950");

    ctx.font = "11px sans-serif";
    ctx.fillStyle = "#58a6ff";
    ctx.fillText("Speed (0-180 km/h)", 10, 14);
    ctx.fillStyle = "#3fb950";
    ctx.fillText("RPM (0-8000 rpm)", 140, 14);
  }

  function healthClass(h) {
    if (h === "OPERATIONAL") return "h-ok";
    if (h === "DEGRADED" || h === "INITIALIZING") return "h-deg";
    return "h-bad";
  }

  function setLamp(id, on, cls = "on") {
    const el = $(id);
    el.classList.remove("on", "crit", "info");
    if (on) el.classList.add(cls);
  }

  function renderEvents(events) {
    const box = $("events-list");
    if (!events || events.length === 0) {
      box.innerHTML = '<div class="empty">No security events recorded.</div>';
      return;
    }
    box.innerHTML = events.map((e) => (
      `<div class="ev-item ${e.severity}"><strong>[${e.severity}] ${e.category}</strong> ` +
      `bus=${e.bus_id} id=${e.can_id} ${e.confirmed ? "(CONFIRMED)" : "(anomaly)"}<br/>${e.message}</div>`
    )).join("");
  }

  function renderTelemetry(t) {
    $("sim-time").textContent = `${t.sim_time_ms.toFixed(1)} ms${t.paused ? " (PAUSED)" : ""}`;
    $("val-speed").textContent = t.vehicle_speed_kmh.toFixed(1);
    $("val-rpm").textContent = t.engine_rpm.toFixed(0);
    $("val-gear").textContent = GEAR_MAP[t.actual_gear] ?? String(t.actual_gear);
    $("val-mode").textContent = `mode ${MODE_MAP[t.shift_mode] ?? t.shift_mode}`;
    $("val-brake").textContent = t.brake_pressure_bar.toFixed(1);
    $("val-coolant").textContent = t.coolant_temp_c.toFixed(1);
    $("val-dtcs").textContent = String(t.total_dtcs);

    const m = t.warning_lamp_mask;
    setLamp("lamp-mil", (m & 0x01) !== 0, "on");
    setLamp("lamp-abs", (m & 0x02) !== 0, "on");
    setLamp("lamp-ovr", (m & 0x04) !== 0, "crit");
    setLamp("lamp-tmo", (m & 0x08) !== 0, "crit");
    setLamp("lamp-tcu", (m & 0x10) !== 0, "on");
    setLamp("lamp-sec", (m & 0x20) !== 0, "crit");
    setLamp("lamp-abs-act", t.abs_active, "info");

    $("ecu-body").innerHTML = ECU_NAMES.map((name, idx) => (
      `<tr><td>${name}</td><td class="${healthClass(t.ecu_health[idx])}">${t.ecu_health[idx]}</td><td>${t.ecu_dtc_count[idx]}</td></tr>`
    )).join("");

    $("gw-ptch").textContent = String(t.gateway.fwd_pt_ch);
    $("gw-chpt").textContent = String(t.gateway.fwd_ch_pt);
    $("gw-pol").textContent = String(t.gateway.drop_policy);
    $("gw-rate").textContent = String(t.gateway.drop_rate);

    $("sec-insp").textContent = String(t.security.frames_inspected);
    $("sec-ev").textContent = String(t.security.total_events);
    $("sec-conf").textContent = String(t.security.confirmed_attacks);
    $("sec-sev").textContent = t.security.max_severity;

    if (t.last_uds && t.last_uds.len > 0) {
      $("uds-out").textContent = `Resp ${t.last_uds.resp_id} (${t.last_uds.len}B): ${t.last_uds.hex}`;
    }

    histSpeed.push(t.vehicle_speed_kmh);
    histRpm.push(t.engine_rpm);
    if (histSpeed.length > MAX_PTS) histSpeed.shift();
    if (histRpm.length > MAX_PTS) histRpm.shift();
    drawChart();
  }

  function connectWs() {
    const proto = location.protocol === "https:" ? "wss" : "ws";
    const ws = new WebSocket(`${proto}://${location.host}/ws`);
    ws.onmessage = (evt) => {
      const msg = JSON.parse(evt.data);
      const ok = Boolean(msg.connected && msg.telemetry);
      $("conn-dot").classList.toggle("on", ok);
      const badge = $("conn-label");
      badge.textContent = ok ? "LIVE IPC" : "DISCONNECTED";
      badge.className = `badge ${ok ? "badge-on" : "badge-off"}`;
      if (ok) renderTelemetry(msg.telemetry);
      renderEvents(msg.events || []);
    };
    ws.onclose = () => {
      $("conn-dot").classList.remove("on");
      $("conn-label").textContent = "DISCONNECTED";
      $("conn-label").className = "badge badge-off";
      setTimeout(connectWs, 1500);
    };
  }

  $("in-thr").oninput = () => { $("lbl-thr").textContent = `${$("in-thr").value}%`; };
  $("in-brk").oninput = () => { $("lbl-brk").textContent = `${$("in-brk").value}%`; };
  $("in-mu").oninput = () => { $("lbl-mu").textContent = Number($("in-mu").value).toFixed(2); };

  $("btn-pause").onclick = () => postJson("/api/control/pause");
  $("btn-resume").onclick = () => postJson("/api/control/resume");
  $("btn-reset").onclick = () => { histSpeed.length = 0; histRpm.length = 0; postJson("/api/control/reset"); };
  $("btn-apply-driver").onclick = () => postJson("/api/control/driver", {
    throttle_pct: Number($("in-thr").value),
    brake_pct: Number($("in-brk").value),
    road_friction_mu: Number($("in-mu").value),
  });
  $("btn-load-scenario").onclick = () => postJson("/api/control/scenario", { name: $("sel-scenario").value });
  $("btn-fault").onclick = () => postJson("/api/control/fault", { fault: $("sel-fault").value });
  $("btn-attack").onclick = () => postJson("/api/control/attack", { attack: $("sel-attack").value, ticks: 25 });
  $("btn-uds-read").onclick = () => postJson("/api/control/uds", { req_id: Number($("sel-uds-ecu").value), sid: 0x19, sub: 0x02, mask: 0x09 });
  $("btn-uds-clear").onclick = () => postJson("/api/control/uds", { req_id: Number($("sel-uds-ecu").value), sid: 0x14 });
  $("btn-uds-reset").onclick = () => postJson("/api/control/uds", { req_id: Number($("sel-uds-ecu").value), sid: 0x11, sub: 0x03 });

  loadScenarios();
  drawChart();
  connectWs();
})();
