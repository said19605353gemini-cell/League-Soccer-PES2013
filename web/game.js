/* League Soccer — PES 2013 Browser Match Engine (v0.7.0)
 * 60 FPS Canvas Pitch, Team-Colored Goal Nets, Pre-Match Choreography,
 * 3-Zone Shot Power Gauge + Shot Slow-Mo & GK Camera Focus, WebAudio + English Context Commentary.
 */
(() => {
  const $ = (id) => document.getElementById(id);

  // Pitch dimensions (meters mapped onto camera viewport)
  const PITCH_W = 105;
  const PITCH_H = 68;
  const HALF_W = PITCH_W / 2;
  const HALF_H = PITCH_H / 2;
  const GOAL_HALF = 4.2;

  let db = { leagues: [], teams: [] };
  let audioEnabled = true;
  let audioCtx = null;
  let lastSpeakAt = 0;

  // UI elements
  const homeLeagueSel = $("home-league");
  const homeTeamSel = $("home-team");
  const awayLeagueSel = $("away-league");
  const awayTeamSel = $("away-team");
  const canvas = $("pitch-canvas");
  const ctx = canvas.getContext("2d");
  const touchHud = $("touch-hud");

  // Input state
  const keys = {};
  const touchState = { sx: 0, sy: 0, sprint: false, pass: false, through: false, cross: false, shoot: false, sw: false };
  let isTouchDevice = ("ontouchstart" in window) || (navigator.maxTouchPoints > 0);
  if (isTouchDevice) touchHud.classList.add("visible");

  // WebAudio SFX synthesizer (clean procedural stadium feedback)
  function ensureAudio() {
    if (!audioEnabled) return null;
    if (!audioCtx) {
      const Ctx = window.AudioContext || window.webkitAudioContext;
      if (Ctx) audioCtx = new Ctx();
    }
    if (audioCtx && audioCtx.state === "suspended") audioCtx.resume().catch(() => {});
    return audioCtx;
  }

  function playTone(freq, dur, type = "sine", vol = 0.14) {
    const ac = ensureAudio();
    if (!ac) return;
    const osc = ac.createOscillator();
    const g = ac.createGain();
    osc.type = type;
    osc.frequency.setValueAtTime(freq, ac.currentTime);
    osc.frequency.exponentialRampToValueAtTime(Math.max(40, freq * 0.55), ac.currentTime + dur);
    g.gain.setValueAtTime(vol, ac.currentTime);
    g.gain.exponentialRampToValueAtTime(0.001, ac.currentTime + dur);
    osc.connect(g).connect(ac.destination);
    osc.start();
    osc.stop(ac.currentTime + dur);
  }

  function playKick(power = 0.6) {
    playTone(130 + power * 70, 0.09, "triangle", 0.12 + power * 0.12);
  }

  function playWhistle() {
    playTone(2650, 0.22, "sine", 0.08);
  }

  function playPost() {
    playTone(720, 0.35, "square", 0.15);
  }

  function playGoalHorn() {
    const ac = ensureAudio();
    if (!ac) return;
    [220, 277, 330, 440].forEach((f, idx) => {
      const osc = ac.createOscillator();
      const g = ac.createGain();
      osc.type = "sawtooth";
      osc.frequency.value = f;
      g.gain.setValueAtTime(0.06, ac.currentTime + idx * 0.05);
      g.gain.exponentialRampToValueAtTime(0.001, ac.currentTime + 1.4);
      osc.connect(g).connect(ac.destination);
      osc.start(ac.currentTime + idx * 0.05);
      osc.stop(ac.currentTime + 1.45);
    });
  }

  function commentate(text, priority = false) {
    $("comm-ticker").textContent = text;
    if (!audioEnabled || !("speechSynthesis" in window)) return;
    const now = performance.now();
    if (!priority && now - lastSpeakAt < 3400) return;
    if (priority) window.speechSynthesis.cancel();
    lastSpeakAt = now;
    const u = new SpeechSynthesisUtterance(text);
    u.lang = "en-GB";
    u.rate = priority ? 1.12 : 1.02;
    u.pitch = priority ? 1.08 : 1.0;
    const voices = window.speechSynthesis.getVoices();
    const gb = voices.find((v) => v.lang.startsWith("en-GB")) || voices.find((v) => v.lang.startsWith("en"));
    if (gb) u.voice = gb;
    window.speechSynthesis.speak(u);
  }

  // Tabs
  $("tab-play").onclick = () => {
    $("tab-play").classList.add("active");
    $("tab-downloads").classList.remove("active");
    $("view-play").classList.remove("hidden");
    $("view-downloads").classList.add("hidden");
  };
  $("tab-downloads").onclick = () => {
    $("tab-downloads").classList.add("active");
    $("tab-play").classList.remove("active");
    $("view-downloads").classList.remove("hidden");
    $("view-play").classList.add("hidden");
  };
  $("btn-audio-toggle").onclick = () => {
    audioEnabled = !audioEnabled;
    $("btn-audio-toggle").textContent = `Ses & EN Spiker: ${audioEnabled ? "AÇIK" : "KAPALI"}`;
    $("btn-audio-toggle").classList.toggle("on", audioEnabled);
    if (!audioEnabled && "speechSynthesis" in window) window.speechSynthesis.cancel();
  };

  // Database loading & selector population
  function teamsInLeague(lid) {
    return db.teams.filter((t) => t.league_id === lid);
  }

  function fillTeamDropdown(leagueSel, teamSel, desiredTeamName) {
    const lid = Number(leagueSel.value);
    const list = teamsInLeague(lid);
    teamSel.innerHTML = "";
    list.forEach((t) => {
      const opt = document.createElement("option");
      opt.value = t.id;
      opt.textContent = `${t.name} (${t.ovr})`;
      teamSel.appendChild(opt);
    });
    if (desiredTeamName) {
      const match = list.find((t) => t.name === desiredTeamName);
      if (match) teamSel.value = match.id;
    }
    renderPreview(teamSel, leagueSel === homeLeagueSel ? "home" : "away");
  }

  function renderPreview(teamSel, side) {
    const tid = Number(teamSel.value);
    const t = db.teams.find((x) => x.id === tid);
    if (!t) return;
    $(`${side}-preview`).innerHTML = `
      <div style="display:flex;align-items:center;gap:10px">
        <div class="kit-swatch" style="background:linear-gradient(135deg, ${t.c1} 50%, ${t.c2} 50%)"></div>
        <div>
          <div style="font-weight:800;font-size:15px">${t.name}</div>
          <div style="font-size:12px;color:#93abc9">${t.short} • FC 2027 Kadrosu</div>
        </div>
      </div>
      <div class="ovr-badge">${t.ovr}</div>
    `;
    $(`${side}-xi`).innerHTML = t.xi
      .map((p) => `<div class="xi-row"><span><b>${p.role}</b> ${p.name}</span><span>${p.ovr}</span></div>`)
      .join("");
  }

  function selectByTeamName(homeName, awayName) {
    const h = db.teams.find((t) => t.name === homeName);
    const a = db.teams.find((t) => t.name === awayName);
    if (h) {
      homeLeagueSel.value = h.league_id;
      fillTeamDropdown(homeLeagueSel, homeTeamSel, h.name);
    }
    if (a) {
      awayLeagueSel.value = a.league_id;
      fillTeamDropdown(awayLeagueSel, awayTeamSel, a.name);
    }
  }

  document.querySelectorAll(".derby-btn").forEach((btn) => {
    btn.onclick = () => selectByTeamName(btn.dataset.home, btn.dataset.away);
  });

  fetch("data/teams.json")
    .then((r) => r.json())
    .then((json) => {
      db = json;
      [homeLeagueSel, awayLeagueSel].forEach((sel) => {
        sel.innerHTML = "";
        db.leagues.forEach((l) => {
          const opt = document.createElement("option");
          opt.value = l.id;
          opt.textContent = l.name;
          sel.appendChild(opt);
        });
      });
      homeLeagueSel.onchange = () => fillTeamDropdown(homeLeagueSel, homeTeamSel);
      awayLeagueSel.onchange = () => fillTeamDropdown(awayLeagueSel, awayTeamSel);
      homeTeamSel.onchange = () => renderPreview(homeTeamSel, "home");
      awayTeamSel.onchange = () => renderPreview(awayTeamSel, "away");
      selectByTeamName("Fenerbahçe", "Galatasaray");
    })
    .catch((err) => console.error("teams.json load error:", err));

  // Match engine state
  let state = null;
  let rafId = 0;

  function makeTeamEntities(teamData, sideDir, isTraining, trainWithGk) {
    const players = [];
    // Roles / slots (1 GK + 6 outfield for crisp 7v7 browser flow)
    const formation = sideDir === 1
      ? [[-HALF_W + 2.5, 0, "GK"], [-34, -14, "LB"], [-35, 0, "CB"], [-34, 14, "RB"], [-16, -9, "CM"], [-16, 9, "CM"], [-6, 0, "ST"]]
      : [[HALF_W - 2.5, 0, "GK"], [34, -14, "RB"], [35, 0, "CB"], [34, 14, "LB"], [16, -9, "CM"], [16, 9, "CM"], [6, 0, "ST"]];

    const xi = teamData.xi || [];
    formation.forEach((f, idx) => {
      if (isTraining && sideDir === -1 && idx === 0 && !trainWithGk) return;
      if (isTraining && sideDir === -1 && idx > 3) return; // fewer defenders in 1-goal training
      const pInfo = xi[idx % Math.max(1, xi.length)] || { name: `Player ${idx + 1}`, short: `P${idx + 1}`, role: f[2], ovr: teamData.ovr };
      players.push({
        id: idx,
        side: sideDir,
        isGk: idx === 0,
        homeX: f[0],
        homeY: f[1],
        x: f[0],
        y: f[1],
        vx: 0,
        vy: 0,
        dirX: sideDir,
        dirY: 0,
        stamina: 1.0,
        name: pInfo.short || pInfo.name,
        ovr: pInfo.ovr || 78,
        cooldown: 0,
      });
    });
    return players;
  }

  function startMatch() {
    ensureAudio();
    const hTeam = db.teams.find((t) => t.id === Number(homeTeamSel.value)) || db.teams[0];
    const aTeam = db.teams.find((t) => t.id === Number(awayTeamSel.value)) || db.teams[1];
    const mode = $("match-mode").value;
    const isTraining = mode.startsWith("train_");
    const trainGk = mode === "train_gk";
    const durationSec = Number($("match-duration").value) || 180;
    const weather = $("match-weather").value;

    $("lobby-panel").classList.add("hidden");
    $("arena-panel").classList.remove("hidden");
    $("btn-toggle-gk").classList.toggle("hidden", !isTraining);
    $("btn-toggle-gk").textContent = `Kaleci: ${trainGk ? "AÇIK" : "KAPALI"} (K)`;

    state = {
      running: true,
      paused: false,
      mode,
      isTraining,
      trainGk,
      weather,
      durationSec,
      elapsed: 0,
      choreoTimer: isTraining ? 1.2 : 4.2,
      slowMoTimer: 0,
      goalWaitTimer: 0,
      bannerText: `${hTeam.name.toUpperCase()} STADIUM CHOREOGRAPHY`,
      home: hTeam,
      away: aTeam,
      scoreH: 0,
      scoreA: 0,
      camX: 0,
      camY: 0,
      camZoom: 1.0,
      shotCharging: false,
      shotPower: 0,
      finesseHold: false,
      shotDramaKeeperFocus: false,
      lastTime: performance.now(),
      controlledIdx: 6,
      lastShooter: null,
      lastTouchSide: 0,
      rain: Array.from({ length: 120 }, () => ({ x: Math.random() * 1280, y: Math.random() * 720 })),
      ball: { x: 0, y: 0, z: 0, vx: 0, vy: 0, vz: 0, owner: null, spin: 0 },
      homePlayers: makeTeamEntities(hTeam, 1, isTraining, trainGk),
      awayPlayers: makeTeamEntities(aTeam, -1, isTraining, trainGk),
    };
    resetPositions();
    playWhistle();
    commentate(`Welcome to ${hTeam.name} versus ${aTeam.name}! Atmosphere is electric tonight!`, true);
    if (rafId) cancelAnimationFrame(rafId);
    rafId = requestAnimationFrame(loop);
  }

  function resetPositions() {
    state.ball = { x: state.isTraining ? -14 : 0, y: 0, z: 0, vx: 0, vy: 0, vz: 0, owner: null, spin: 0 };
    state.homePlayers.forEach((p) => {
      p.x = state.isTraining ? Math.max(-22, p.homeX + 20) : p.homeX;
      p.y = p.homeY;
      p.vx = 0; p.vy = 0;
    });
    state.awayPlayers.forEach((p) => {
      p.x = p.homeX;
      p.y = p.homeY;
      p.vx = 0; p.vy = 0;
    });
    state.controlledIdx = Math.max(0, state.homePlayers.length - 1);
    if (state.isTraining && state.homePlayers[state.controlledIdx]) {
      state.homePlayers[state.controlledIdx].x = -14.8;
      state.homePlayers[state.controlledIdx].y = 0;
    }
  }

  function toggleTrainingKeeper() {
    if (!state || !state.isTraining) return;
    state.trainGk = !state.trainGk;
    $("btn-toggle-gk").textContent = `Kaleci: ${state.trainGk ? "AÇIK" : "KAPALI"} (K)`;
    state.awayPlayers = makeTeamEntities(state.away, -1, true, state.trainGk);
    resetPositions();
    state.bannerText = state.trainGk ? "TRAINING GK: ON" : "TRAINING GK: OFF";
    commentate(state.trainGk ? "Goalkeeper added to goal for shooting practice." : "Open goal drill enabled.");
  }

  $("btn-kickoff").onclick = startMatch;
  $("btn-restart").onclick = startMatch;
  $("btn-toggle-gk").onclick = toggleTrainingKeeper;
  $("btn-back-lobby").onclick = () => {
    if (rafId) cancelAnimationFrame(rafId);
    state = null;
    $("arena-panel").classList.add("hidden");
    $("lobby-panel").classList.remove("hidden");
  };

  // Input listeners
  window.addEventListener("keydown", (e) => {
    const code = e.code;
    keys[code] = true;
    if (!state || !state.running) return;
    if (["ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight", "Space"].includes(code)) e.preventDefault();
    if (code === "KeyK") toggleTrainingKeeper();
    if (code === "KeyP" || code === "Escape") state.paused = !state.paused;
    if (code === "KeyQ") switchNearestHome();
    if (code === "KeyD" && !state.shotCharging && state.ball.owner && state.ball.owner.side === 1) {
      state.shotCharging = true;
      state.shotPower = 0.08;
      state.finesseHold = Boolean(keys["ShiftLeft"] || keys["ShiftRight"]);
    }
    if (code === "KeyS" && state.ball.owner && state.ball.owner.side === 1) doPass("short");
    if (code === "KeyW" && state.ball.owner && state.ball.owner.side === 1) doPass("through");
    if (code === "KeyA" && state.ball.owner && state.ball.owner.side === 1) doPass("cross");
  });

  window.addEventListener("keyup", (e) => {
    keys[e.code] = false;
    if (e.code === "KeyD" && state && state.shotCharging) {
      releaseShot();
    }
  });

  // Touch bindings
  const stickZone = $("touch-stick-zone");
  const stickKnob = $("touch-stick-knob");
  let stickTouchId = null;
  function updateStickTouch(cx, cy) {
    const rect = stickZone.getBoundingClientRect();
    const ox = rect.left + rect.width / 2;
    const oy = rect.top + rect.height / 2;
    const maxR = rect.width * 0.42;
    let dx = (cx - ox) / maxR;
    let dy = (cy - oy) / maxR;
    const d = Math.hypot(dx, dy);
    if (d > 1) { dx /= d; dy /= d; }
    touchState.sx = d < 0.12 ? 0 : dx;
    touchState.sy = d < 0.12 ? 0 : dy;
    stickKnob.style.transform = `translate(calc(-50% + ${touchState.sx * 36}px), calc(-50% + ${touchState.sy * 36}px))`;
  }
  stickZone.addEventListener("touchstart", (e) => {
    e.preventDefault();
    if (stickTouchId === null && e.changedTouches[0]) {
      stickTouchId = e.changedTouches[0].identifier;
      updateStickTouch(e.changedTouches[0].clientX, e.changedTouches[0].clientY);
    }
  }, { passive: false });
  stickZone.addEventListener("touchmove", (e) => {
    e.preventDefault();
    for (const t of e.changedTouches) {
      if (t.identifier === stickTouchId) updateStickTouch(t.clientX, t.clientY);
    }
  }, { passive: false });
  stickZone.addEventListener("touchend", (e) => {
    for (const t of e.changedTouches) {
      if (t.identifier === stickTouchId) {
        stickTouchId = null;
        touchState.sx = 0; touchState.sy = 0;
        stickKnob.style.transform = "translate(-50%, -50%)";
      }
    }
  });

  document.querySelectorAll(".t-btn").forEach((btn) => {
    const act = btn.dataset.act;
    btn.addEventListener("touchstart", (e) => {
      e.preventDefault();
      if (!state) return;
      if (act === "sprint") touchState.sprint = true;
      if (act === "switch") switchNearestHome();
      if (act === "pass" && state.ball.owner?.side === 1) doPass("short");
      if (act === "through" && state.ball.owner?.side === 1) doPass("through");
      if (act === "cross" && state.ball.owner?.side === 1) doPass("cross");
      if (act === "shoot" && state.ball.owner?.side === 1) {
        state.shotCharging = true;
        state.shotPower = 0.08;
      }
    }, { passive: false });
    btn.addEventListener("touchend", () => {
      if (act === "sprint") touchState.sprint = false;
      if (act === "shoot" && state?.shotCharging) releaseShot();
    });
  });

  function switchNearestHome() {
    if (!state) return;
    let bestIdx = 1;
    let bestD = 1e9;
    state.homePlayers.forEach((p, idx) => {
      if (p.isGk) return;
      const d = Math.hypot(p.x - state.ball.x, p.y - state.ball.y);
      if (d < bestD) { bestD = d; bestIdx = idx; }
    });
    state.controlledIdx = bestIdx;
  }

  function releaseShot() {
    if (!state) return;
    state.shotCharging = false;
    const shooter = state.ball.owner;
    if (!shooter || shooter.side !== 1) return;
    const pwr = Math.max(0.15, Math.min(1.0, state.shotPower));
    const goalX = HALF_W;
    const inDir = readHumanMove();
    // 3-zone sensitive PES13 physics
    const aimY = Math.abs(inDir.y) > 0.15 ? inDir.y * (GOAL_HALF * 0.85) : ((shooter.y > 0 ? -1 : 1) * GOAL_HALF * 0.65);
    const dx = goalX - state.ball.x;
    const dy = aimY - state.ball.y;
    const dist = Math.max(4, Math.hypot(dx, dy));
    let speed = 24 + pwr * 25;
    let vz = 3.2;
    let scatter = 0;

    if (pwr < 0.32) {
      speed = 21 + (pwr / 0.32) * 8;
      vz = 2.0 + Math.random() * 2.5;
    } else if (pwr <= 0.84) {
      speed = 32 + ((pwr - 0.32) / 0.52) * 14;
      vz = 5.0 + Math.random() * 4.5;
    } else {
      // Over-held full bar: rockets high / wide over the crossbar
      speed = 46 + (pwr - 0.84) * 20;
      vz = 11.5 + Math.random() * 5.0;
      scatter = (Math.random() - 0.5) * 3.8;
    }

    const len = Math.max(0.01, Math.hypot(dx, dy + scatter));
    state.ball.owner = null;
    state.ball.vx = (dx / len) * speed;
    state.ball.vy = ((dy + scatter) / len) * speed;
    state.ball.vz = vz;
    state.ball.spin = state.finesseHold ? (dy >= 0 ? -7.5 : 7.5) : 0;
    state.lastShooter = shooter;
    state.lastTouchSide = 1;
    shooter.cooldown = 0.35;
    state.slowMoTimer = 0.66;
    state.shotDramaKeeperFocus = true;
    playKick(pwr);
    if (dist > 22) {
      commentate(`${shooter.name} tries his luck from thirty yards! Cracking strike!`);
    } else {
      commentate(`${shooter.name} lets fly!`);
    }
  }

  function doPass(kind) {
    const passer = state.ball.owner;
    if (!passer) return;
    const move = readHumanMove();
    const candidates = state.homePlayers.filter((p) => p !== passer);
    let target = candidates[0];
    let bestScore = -1e9;
    candidates.forEach((p) => {
      const dx = p.x - passer.x;
      const dy = p.y - passer.y;
      const d = Math.max(1, Math.hypot(dx, dy));
      const dot = (dx / d) * (move.x || 1) + (dy / d) * move.y;
      const sc = dot * 3.0 - d * 0.04 + (kind === "through" ? (dx > 2 ? 1.8 : -2) : 0);
      if (sc > bestScore) { bestScore = sc; target = p; }
    });
    if (!target) return;
    // Lead through-balls ahead into space
    const leadX = kind === "through" ? 9.5 : (kind === "cross" ? 6.0 : 2.2);
    const tx = Math.min(HALF_W - 2, target.x + leadX);
    const ty = target.y;
    const dx = tx - state.ball.x;
    const dy = ty - state.ball.y;
    const dist = Math.max(1, Math.hypot(dx, dy));
    const speed = Math.min(34, (kind === "through" ? 20 : 18) + dist * 0.42);
    state.ball.owner = null;
    state.ball.vx = (dx / dist) * speed;
    state.ball.vy = (dy / dist) * speed;
    state.ball.vz = kind === "cross" ? 9.2 : 1.2;
    passer.cooldown = 0.28;
    state.lastTouchSide = 1;
    state.controlledIdx = state.homePlayers.indexOf(target);
    playKick(0.45);
    if (kind === "cross") commentate("Whipped cross into the penalty area!");
    else if (kind === "through") {
      target.vx = 7.8; // Striker cuts ahead of defender!
      commentate(`Incisive through ball looking for ${target.name}!`);
    }
  }

  function readHumanMove() {
    let x = touchState.sx;
    let y = touchState.sy;
    if (keys["ArrowLeft"]) x -= 1;
    if (keys["ArrowRight"]) x += 1;
    if (keys["ArrowUp"]) y -= 1;
    if (keys["ArrowDown"]) y += 1;

    // HTML5 Gamepad API polling
    const pads = navigator.getGamepads ? navigator.getGamepads() : [];
    const pad = pads && pads[0];
    if (pad) {
      if (Math.abs(pad.axes[0]) > 0.16) x += pad.axes[0];
      if (Math.abs(pad.axes[1]) > 0.16) y += pad.axes[1];
      if (pad.buttons[0]?.pressed && state?.ball.owner?.side === 1) doPass("short");
      if (pad.buttons[1]?.pressed && state?.ball.owner?.side === 1) {
        if (!state.shotCharging) { state.shotCharging = true; state.shotPower = 0.55; releaseShot(); }
      }
    }

    const len = Math.hypot(x, y);
    if (len > 1) { x /= len; y /= len; }
    return { x, y, sprint: Boolean(keys["KeyE"] || keys["ShiftLeft"] || touchState.sprint || pad?.buttons[7]?.pressed) };
  }

  function loop(now) {
    if (!state) return;
    const rawDt = Math.min(0.05, (now - state.lastTime) / 1000);
    state.lastTime = now;

    if (!state.paused) {
      let dt = rawDt;
      if (state.slowMoTimer > 0) {
        state.slowMoTimer = Math.max(0, state.slowMoTimer - rawDt);
        dt *= 0.45; // PES 2013 brief ~30fps shot slow-mo
        if (state.slowMoTimer <= 0.12) state.shotDramaKeeperFocus = false;
      }
      step(dt, rawDt);
    }
    draw();
    rafId = requestAnimationFrame(loop);
  }

  function step(dt, realDt) {
    if (state.choreoTimer > 0) {
      state.choreoTimer = Math.max(0, state.choreoTimer - realDt);
      if (state.choreoTimer === 0) state.bannerText = "";
      return;
    }
    if (state.goalWaitTimer > 0) {
      state.goalWaitTimer -= realDt;
      if (state.goalWaitTimer <= 0) {
        state.bannerText = "";
        resetPositions();
        playWhistle();
      }
      return;
    }

    state.elapsed += realDt;
    if (!state.isTraining && state.elapsed >= state.durationSec) {
      state.paused = true;
      state.bannerText = `FULL TIME: ${state.scoreH} - ${state.scoreA}`;
      playWhistle();
      commentate(`Full time! Final score ${state.home.name} ${state.scoreH}, ${state.away.name} ${state.scoreA}!`, true);
      updateScoreboard();
      return;
    }

    if (state.shotCharging) {
      state.shotPower = Math.min(1.0, state.shotPower + realDt * 1.15);
    }

    // Move Home players
    const move = readHumanMove();
    const ctrl = state.homePlayers[state.controlledIdx];
    state.homePlayers.forEach((p, idx) => {
      p.cooldown = Math.max(0, p.cooldown - dt);
      if (p === ctrl) {
        const spd = move.sprint ? 9.4 : 6.9;
        p.vx = move.x * spd;
        p.vy = move.y * spd;
      } else if (p.isGk) {
        const ty = Math.max(-GOAL_HALF + 0.8, Math.min(GOAL_HALF - 0.8, state.ball.y * 0.55));
        p.vx = (-HALF_W + 2.5 - p.x) * 4.0;
        p.vy = (ty - p.y) * 5.2;
      } else {
        // Teammate AI: support runs into the penalty box when user carries wide/high!
        const pushBox = state.ball.x > 8 ? 16 : (state.ball.x > -10 ? 8 : -6);
        const tx = Math.min(HALF_W - 6, p.homeX + 18 + pushBox);
        const ty = p.homeY + (state.ball.y - p.homeY) * 0.25;
        const dx = tx - p.x;
        const dy = ty - p.y;
        const d = Math.hypot(dx, dy);
        p.vx = d > 0.6 ? (dx / d) * 6.0 : 0;
        p.vy = d > 0.6 ? (dy / d) * 6.0 : 0;
      }
      p.x = Math.max(-HALF_W + 0.5, Math.min(HALF_W - 0.5, p.x + p.vx * dt));
      p.y = Math.max(-HALF_H + 0.5, Math.min(HALF_H - 0.5, p.y + p.vy * dt));
    });

    // Move Away CPU players + Keeper
    state.awayPlayers.forEach((p) => {
      p.cooldown = Math.max(0, p.cooldown - dt);
      if (p.isGk) {
        const ty = Math.max(-GOAL_HALF + 0.6, Math.min(GOAL_HALF - 0.6, state.ball.y * 0.68));
        p.vx = (HALF_W - 2.3 - p.x) * 4.0;
        p.vy = (ty - p.y) * 5.4;
      } else {
        const ballOwnerSide = state.ball.owner ? state.ball.owner.side : 0;
        if (ballOwnerSide === -1 && state.ball.owner === p) {
          // Carry toward home goal and shoot if inside box
          p.vx = -6.8;
          p.vy = -p.y * 0.4;
          if (p.x < -28 && Math.random() < dt * 1.4) {
            state.ball.owner = null;
            state.ball.vx = -29;
            state.ball.vy = (Math.random() - 0.5) * 6;
            state.ball.vz = 4.2;
            p.cooldown = 0.5;
            state.slowMoTimer = 0.55;
            playKick(0.7);
            commentate("Quick counter shot from the visitors!");
          }
        } else {
          // Press nearest to ball or hold shape
          const dBall = Math.hypot(state.ball.x - p.x, state.ball.y - p.y);
          const tx = dBall < 18 ? state.ball.x : p.homeX;
          const ty = dBall < 18 ? state.ball.y : p.homeY;
          const dx = tx - p.x;
          const dy = ty - p.y;
          const d = Math.hypot(dx, dy);
          const spd = state.isTraining ? 4.4 : 6.3;
          p.vx = d > 0.5 ? (dx / d) * spd : 0;
          p.vy = d > 0.5 ? (dy / d) * spd : 0;
        }
      }
      p.x = Math.max(-HALF_W + 0.5, Math.min(HALF_W - 0.5, p.x + p.vx * dt));
      p.y = Math.max(-HALF_H + 0.5, Math.min(HALF_H - 0.5, p.y + p.vy * dt));
    });

    // Ball physics & pickups / saves
    const b = state.ball;
    if (b.owner) {
      const o = b.owner;
      const spd = Math.hypot(o.vx, o.vy);
      if (spd > 0.2) { o.dirX = o.vx / spd; o.dirY = o.vy / spd; }
      b.x = o.x + o.dirX * 1.1;
      b.y = o.y + o.dirY * 1.1;
      b.z = 0; b.vx = 0; b.vy = 0; b.vz = 0;
    } else {
      b.x += b.vx * dt;
      b.y += b.vy * dt;
      b.vy += b.spin * dt * 2.8; // finesse curve
      b.z = Math.max(0, b.z + b.vz * dt);
      if (b.z > 0) b.vz -= 9.81 * dt;
      if (b.z <= 0 && b.vz < -1.2) { b.vz = -b.vz * 0.55; }
      else if (b.z <= 0) { b.vz = 0; b.vx *= Math.pow(0.28, dt); b.vy *= Math.pow(0.28, dt); }
      b.spin *= Math.pow(0.3, dt);

      // Pickup / GK diving parry check
      const all = [...state.homePlayers, ...state.awayPlayers];
      for (const p of all) {
        if (p.cooldown > 0) continue;
        const d = Math.hypot(p.x - b.x, p.y - b.y);
        const reach = p.isGk ? 1.85 : 1.15;
        if (d < reach && b.z < (p.isGk ? 2.4 : 1.3)) {
          const speed = Math.hypot(b.vx, b.vy);
          if (p.isGk && speed >= 21.5) {
            // Hard shot -> realistic diving parry instead of catching!
            p.cooldown = 0.45;
            b.vx = -p.side * 8.5;
            b.vy = (b.y >= 0 ? 1 : -1) * 11.5;
            b.vz = 3.2;
            state.slowMoTimer = 0;
            state.shotDramaKeeperFocus = false;
            playKick(0.5);
            commentate("What a reflex parry by the goalkeeper! Pushed wide of the post!", true);
          } else {
            b.owner = p;
            state.lastTouchSide = p.side;
            state.slowMoTimer = 0;
            state.shotDramaKeeperFocus = false;
            if (p.side === 1) state.controlledIdx = state.homePlayers.indexOf(p);
          }
          break;
        }
      }

      // Goal & boundary checks
      if (Math.abs(b.x) >= HALF_W) {
        if (Math.abs(b.y) < GOAL_HALF && b.z < 2.55) {
          const scoredRight = b.x > 0;
          if (scoredRight) state.scoreH++; else state.scoreA++;
          state.slowMoTimer = 0;
          state.shotDramaKeeperFocus = false;
          state.goalWaitTimer = 2.6;
          b.vx *= 0.15; b.vy *= 0.15; // Caught inside net!
          playGoalHorn();
          const eq = state.scoreH === state.scoreA;
          const scorerName = state.lastShooter ? state.lastShooter.name : (scoredRight ? state.home.short : state.away.short);
          state.bannerText = `GOOOAL! ${scorerName.toUpperCase()}!`;
          commentate(eq ? `GOOOAL! ${scorerName} fires in the equalizer!` : `GOOOAL! Brilliant finish by ${scorerName}!`, true);
          updateScoreboard();
          return;
        } else if (Math.abs(b.y) < GOAL_HALF + 1.2 && Math.abs(b.y) >= GOAL_HALF - 0.3 && b.z < 2.6) {
          b.vx = -b.vx * 0.65;
          b.x = Math.sign(b.x) * (HALF_W - 0.4);
          playPost();
          commentate("Off the woodwork! Inches away from a sensational goal!", true);
        } else {
          // Over crossbar / wide -> reset smoothly
          if (b.z >= 2.55) commentate("Just over the crossbar! Caught that too heavily.");
          resetPositions();
        }
      }
      if (Math.abs(b.y) > HALF_H) {
        b.y = Math.sign(b.y) * (HALF_H - 0.8);
        b.vy = -b.vy * 0.55;
      }
    }

    // Subtle GK focus blend on dangerous shot
    let tx = b.x * 0.72;
    let ty = b.y * 0.48;
    let tZoom = 1.0;
    if (state.shotDramaKeeperFocus) {
      tx = tx * 0.78 + HALF_W * 0.22;
      tZoom = 1.12;
    }
    state.camX += (tx - state.camX) * Math.min(1, realDt * 6);
    state.camY += (ty - state.camY) * Math.min(1, realDt * 6);
    state.camZoom += (tZoom - state.camZoom) * Math.min(1, realDt * 7);
    updateScoreboard();
  }

  function updateScoreboard() {
    if (!state) return;
    $("sb-home").textContent = state.home.short;
    $("sb-away").textContent = state.away.short;
    $("sb-score").textContent = `${state.scoreH} - ${state.scoreA}`;
    const mm = Math.floor(state.elapsed / 60);
    const ss = Math.floor(state.elapsed % 60);
    $("sb-clock").textContent = `${String(mm).padStart(2, "0")}:${String(ss).padStart(2, "0")}`;
  }

  function draw() {
    const w = canvas.width;
    const h = canvas.height;
    ctx.clearRect(0, 0, w, h);

    // Night sky / crowd stands
    ctx.fillStyle = state.weather === "day" ? "#1e4b8a" : "#061124";
    ctx.fillRect(0, 0, w, h);

    // Crowd cards & Choreography banner
    const numCards = 48;
    for (let i = 0; i < numCards; i++) {
      const wave = state.choreoTimer > 0 ? Math.sin(performance.now() * 0.008 + i * 0.6) > 0 : false;
      ctx.fillStyle = wave ? state.home.c1 : (i % 2 === 0 ? state.home.c2 : "#1a2b44");
      ctx.fillRect((w / numCards) * i + 2, 6, w / numCards - 6, 18);
    }

    ctx.save();
    const scale = 12.2 * state.camZoom;
    ctx.translate(w / 2 - state.camX * scale, h / 2 - state.camY * scale);

    // Striped grass pitch
    const stripeW = PITCH_W / 14;
    for (let i = 0; i < 14; i++) {
      ctx.fillStyle = i % 2 === 0 ? "#1b7834" : "#21873c";
      ctx.fillRect((-HALF_W + i * stripeW) * scale, -HALF_H * scale, stripeW * scale + 1, PITCH_H * scale);
    }

    // Pitch chalk lines
    ctx.strokeStyle = "rgba(255,255,255,0.88)";
    ctx.lineWidth = 2.4;
    ctx.strokeRect(-HALF_W * scale, -HALF_H * scale, PITCH_W * scale, PITCH_H * scale);
    ctx.beginPath();
    ctx.moveTo(0, -HALF_H * scale);
    ctx.lineTo(0, HALF_H * scale);
    ctx.stroke();
    ctx.beginPath();
    ctx.arc(0, 0, 9.15 * scale, 0, Math.PI * 2);
    ctx.stroke();
    ctx.strokeRect(-HALF_W * scale, -18 * scale, 16.5 * scale, 36 * scale);
    ctx.strokeRect((HALF_W - 16.5) * scale, -18 * scale, 16.5 * scale, 36 * scale);

    // Team-colored striped goal nets (Left = Home colors, Right = Away colors)
    function drawNet(xLeft, width, c1, c2) {
      const x = xLeft * scale;
      const y = -GOAL_HALF * scale;
      const nw = width * scale;
      const nh = GOAL_HALF * 2 * scale;
      const stripes = 6;
      for (let s = 0; s < stripes; s++) {
        ctx.fillStyle = s % 2 === 0 ? c1 : c2;
        ctx.globalAlpha = 0.42;
        ctx.fillRect(x, y + (nh / stripes) * s, nw, nh / stripes);
      }
      ctx.globalAlpha = 1;
      ctx.strokeStyle = "#ffffff";
      ctx.lineWidth = 2.5;
      ctx.strokeRect(x, y, nw, nh);
    }
    drawNet(-HALF_W - 2.4, 2.4, state.home.c1, state.home.c2);
    drawNet(HALF_W, 2.4, state.away.c1, state.away.c2);

    // Draw players
    function drawPlayer(p, teamData, isCtrl) {
      const px = p.x * scale;
      const py = p.y * scale;
      // Ground shadow
      ctx.fillStyle = "rgba(0,0,0,0.35)";
      ctx.beginPath();
      ctx.ellipse(px, py + 7, 10, 5, 0, 0, Math.PI * 2);
      ctx.fill();

      // Jersey body
      ctx.fillStyle = p.isGk ? "#f5b924" : teamData.c1;
      ctx.strokeStyle = teamData.c2;
      ctx.lineWidth = 2.5;
      ctx.beginPath();
      ctx.arc(px, py, 10.5, 0, Math.PI * 2);
      ctx.fill();
      ctx.stroke();

      // PES13 floating overhead name + stamina bar for controlled player
      if (isCtrl) {
        ctx.fillStyle = "rgba(5, 14, 30, 0.85)";
        ctx.fillRect(px - 36, py - 29, 72, 15);
        ctx.fillStyle = "#2dc3ff";
        ctx.fillRect(px - 34, py - 16, 68 * p.stamina, 3);
        ctx.fillStyle = "#ffffff";
        ctx.font = "bold 11px Segoe UI, sans-serif";
        ctx.textAlign = "center";
        ctx.fillText(p.name, px, py - 18);
      }
    }
    const ctrl = state.homePlayers[state.controlledIdx];
    state.homePlayers.forEach((p) => drawPlayer(p, state.home, p === ctrl));
    state.awayPlayers.forEach((p) => drawPlayer(p, state.away, false));

    // Draw ball (scales slightly with Z height + shadow offset)
    const b = state.ball;
    ctx.fillStyle = "rgba(0,0,0,0.38)";
    ctx.beginPath();
    ctx.ellipse(b.x * scale, b.y * scale + 4, 6.5, 4, 0, 0, Math.PI * 2);
    ctx.fill();

    ctx.fillStyle = "#ffffff";
    ctx.strokeStyle = "#111";
    ctx.lineWidth = 1.6;
    ctx.beginPath();
    ctx.arc(b.x * scale, b.y * scale - b.z * scale * 0.45, 6.2 + b.z * 0.55, 0, Math.PI * 2);
    ctx.fill();
    ctx.stroke();

    ctx.restore();

    // Rain overlay if rainy
    if (state.weather === "rain") {
      ctx.strokeStyle = "rgba(180, 215, 255, 0.28)";
      ctx.lineWidth = 1.2;
      ctx.beginPath();
      state.rain.forEach((r) => {
        r.x = (r.x - 4 + w) % w;
        r.y = (r.y + 14) % h;
        ctx.moveTo(r.x, r.y);
        ctx.lineTo(r.x - 5, r.y + 14);
      });
      ctx.stroke();
    }

    // Shot Power Gauge HUD (bottom-left)
    if (state.shotCharging) {
      const gx = 32;
      const gy = h - 42;
      ctx.fillStyle = "rgba(6, 15, 30, 0.88)";
      ctx.fillRect(gx, gy, 240, 20);
      ctx.fillStyle = state.shotPower < 0.32 ? "#28c76f" : (state.shotPower <= 0.84 ? "#ff9f43" : "#ea5455");
      ctx.fillRect(gx + 3, gy + 3, 234 * state.shotPower, 14);
      ctx.strokeStyle = "#88d8ff";
      ctx.strokeRect(gx, gy, 240, 20);
    }

    // Choreography / Goal / Full-Time Broadcast Banner
    if (state.bannerText) {
      ctx.fillStyle = "rgba(6, 18, 38, 0.86)";
      ctx.fillRect(w * 0.18, h * 0.41, w * 0.64, 68);
      ctx.strokeStyle = "#f5b924";
      ctx.lineWidth = 2;
      ctx.strokeRect(w * 0.18, h * 0.41, w * 0.64, 68);
      ctx.fillStyle = "#ffffff";
      ctx.font = "900 28px Segoe UI, sans-serif";
      ctx.textAlign = "center";
      ctx.fillText(state.bannerText, w / 2, h * 0.41 + 44);
    }
  }
})();
