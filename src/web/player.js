import { readInstrument } from "./kotone.js";
import { library, readMidi, writeMidi, blank, timeline, at, clamp, clock } from "./midi.js";
import {
  $,
  all,
  click,
  icon,
  tr,
  active,
  element,
  button,
  options,
  translate,
  get,
  put,
  prefs,
  toast,
  error,
  range,
} from "./ui.js";
import { Transport } from "./transport.js";
import { Rack, instruments } from "./instruments.js";
import { Stage } from "./stage.js";
import { Roll } from "./roll.js";
import { Input } from "./input.js";

let song, stage, roll, input;
let panel = "",
  idleTimer,
  draftTimer,
  loading = 0,
  editing = false,
  switching = false;
let markers = [null, null],
  scrubbing = false;
const audio = new Transport(
  () => {
    if (audio.repeat === "all" && song.id) switchSong(1, true);
    else sync();
  },
  (e) => {
    sync();
    error(e);
  },
);
const rack = new Rack(audio);
const history = [],
  future = [];

function show(id = "") {
  panel = id;
  $("panel").hidden = !id;
  for (const el of all("[data-panel]")) el.setAttribute("aria-expanded", String(el.dataset.panel === id));
  if (id) {
    for (const el of all("#panel section")) el.hidden = el.id !== id;
    const bottom = ["capture", "loops", "speedPanel", "camera", "input"].includes(id);
    $("panel").className = [
      bottom ? "bottom" : "top",
      ["library", "speedPanel"].includes(id) ? "start" : "",
      ["capture", "loops"].includes(id) ? "center" : "",
      id === "instrument" ? "large" : "",
    ].join(" ");
    $("panel").scrollTop = 0;
    $("heading").textContent = tr($(id).dataset.name);
    if (id === "library") libraryUI();
    if (id === "loops") loopUI();
  }
  wake();
}

function wake() {
  document.body.classList.remove("idle");
  clearTimeout(idleTimer);
  if (panel || editing || !audio.playing || audio.recording || scrubbing) return;
  idleTimer = setTimeout(() => {
    if (!panel && !editing && audio.playing && !audio.recording && !scrubbing)
      document.body.classList.add("idle");
  }, 2250);
}

function displayTime(seconds) {
  return (
    clock(seconds) +
    (audio.score?.duration && audio.score.duration < 10 ? "." + (Math.floor(seconds * 10) % 10) : "")
  );
}

function sync() {
  if (audio.playing && waiting) endIntro();
  document.body.classList.toggle("playing", audio.playing);
  icon($("play"), audio.playing ? "Pause" : "Play", audio.playing ? "Pause" : "Play");
  icon($("record"), audio.recording ? "Square" : "Circle", audio.recording ? "Stop recording" : "Record");
  $("recStatus").hidden = !audio.recording;
  for (const id of [
    "seek",
    "new",
    "empty",
    "next",
    "prev",
    "saveMidi",
    "export",
    "erase",
    "loop",
    "openMidi",
    "import",
  ])
    $(id).disabled = audio.recording;
  $("credit").hidden = !song?.id;
  const title = song?.id ? tr(song.title) : song?.title;
  $("title").textContent = title || "Kotone";
  $("composer").textContent = song?.composer || rack.pack?.name || "";
  $("title").style.fontSize = title?.length > 26 ? "clamp(20px, 2.8vw, 43px)" : "";
  $("total").textContent = displayTime(audio.score?.duration ?? 0);
  $("play").disabled = !rack.pack || !song;
  $("undo").disabled = audio.recording || !history.length;
  $("redo").disabled = audio.recording || !future.length;
  document.title = song ? title + " · Kotone" : "Kotone";
  wake();
}

function settings() {
  stage?.configure(prefs);
  roll?.refresh();
  put("settings", prefs);
  $("language").value = prefs.language;
  $("reduce").checked = prefs.reduce;
  $("stable").checked = prefs.stable;
  options(
    $("quality"),
    ["Auto", "Low", "Medium", "High", "Ultra"].map((q) => [q.toLowerCase(), tr(q)]),
    prefs.quality,
  );
  $("colors").replaceChildren();
  for (const color of ["#486dff", "#41d3ea", "#9f6aff", "#ffad59", "#42dcac"]) {
    const b = button($("colors"), "", () => {
      prefs.color = color;
      settings();
    });
    b.style.backgroundColor = color;
    b.setAttribute("aria-label", color);
    active(b, prefs.color === color);
  }
  $("angles").replaceChildren();
  for (const [id, name] of [
    ["cinema", "Cinematic"],
    ["classic", "Classic"],
    ["low", "Low angle"],
    ["close", "Close-up"],
    ["orbit", "Orbit"],
    ["free", "Free"],
  ]) {
    const b = button($("angles"), tr(name), () => {
      if (stage) stage.liveView = false;
      prefs.camera = id;
      prefs.stable = false;
      if (id !== "classic") prefs.reduce = false;
      settings();
      show();
    });
    active(b, (prefs.stable || prefs.reduce ? "classic" : prefs.camera) === id);
  }
  volume();
}

function volume() {
  const fader = $("volume");
  range(fader, prefs.volume);
  const db = prefs.volume ? (20 * Math.log10(prefs.volume)).toFixed(1) : "−∞";
  const level = Math.round(prefs.volume * 100) + "% · " + db + " dB";
  fader.title = tr("Volume") + " · " + level;
  fader.setAttribute("aria-valuetext", level);
  audio.setVolume(prefs.volume, prefs.muted);
  icon($("mute"), prefs.muted || !prefs.volume ? "VolumeX" : "Volume2", prefs.muted ? "Unmute" : "Mute");
  put("settings", prefs);
}

function localize() {
  translate();
  settings();
  rack.draw();
  loopUI();
  sync();
  if (panel) show(panel);
}

let autoplayPending = true;
let waiting = false;

function waitForTap() {
  if (!stage || editing) return toast(tr("Press Play to start audio"));
  waiting = true;
  $("startHint").hidden = false;
}

function endIntro() {
  waiting = false;
  $("startHint").hidden = true;
}

async function autoplay() {
  if (!autoplayPending || !song?.notes.length || !rack.pack) return;
  // A blocked resume can stay pending indefinitely. Leave manual playback available.
  try {
    const unlocked = audio.unlock();
    if (audio.context?.state === "suspended") waitForTap();
    await unlocked;
    if (autoplayPending && audio.context.state === "running") await toggle();
  } catch (e) {
    if (autoplayPending) {
      if (e.name === "NotAllowedError") waitForTap();
      else {
        endIntro();
        error(e);
      }
    }
  }
}

async function toggle() {
  endIntro();
  autoplayPending = false;
  if (!song || switching) return;
  if (audio.recording) return input.stop();
  if (audio.playing) audio.pause();
  else {
    if (!audio.score.notes.length) return toast(tr("No notes yet"));
    switching = true;
    try {
      await rack.ready();
      audio.play();
    } catch (e) {
      error(e);
    } finally {
      switching = false;
    }
  }
  sync();
}

function setSpeed(value) {
  audio.setSpeed(value);
  $("speed").textContent = value + "×";
  range($("rate"), value);
  for (const b of $("speeds").children) active(b, b.textContent === value + "×");
}

function loopUI() {
  const [a, b] = markers;
  $("setA").textContent = "A  " + (a == null ? "—" : clock(a));
  $("setB").textContent = "B  " + (b == null ? "—" : clock(b));
  $("region").hidden = !audio.loop;
  if (audio.loop && audio.score.duration) {
    $("region").style.left = (100 * a) / audio.score.duration + "%";
    $("region").style.width = (100 * (b - a)) / audio.score.duration + "%";
  }
  $("modes").replaceChildren();
  for (const [mode, name] of [
    ["off", "Off"],
    ["one", "Repeat one"],
    ["all", "Play all"],
  ]) {
    const el = button($("modes"), tr(name), () => mark(null, mode));
    active(el, !audio.loop && audio.repeat === mode);
  }
  icon($("loop"), audio.repeat === "one" ? "Repeat1" : audio.repeat === "all" ? "ListMusic" : "Repeat", "Loop");
  active($("loop"), !!audio.loop || audio.repeat !== "off");
}

function mark(index, repeat = audio.repeat) {
  if (audio.recording) return toast(tr("Finish recording first"));
  const position = audio.time;
  if (index == null) markers = [null, null];
  else markers[index] = Math.min(position, audio.score.duration);
  const [a, b] = markers;
  if (a != null && b != null && b - a < 0.08) {
    markers[1] = null;
    toast(tr("B must follow A"));
  }
  audio.loop = markers.every((n) => n != null) ? [...markers] : null;
  audio.repeat = audio.loop ? "off" : repeat;
  if (audio.playing) audio.seek(audio.loop ? a : position);
  loopUI();
}

function saveDraft() {
  clearTimeout(draftTimer);
  if (song?.edited) put("draft", song);
}

function checkpoint() {
  if (audio.recording) return;
  history.push(structuredClone(song));
  if (history.length > 18) history.shift();
  future.length = 0;
}

function changed(restart = true) {
  song.edited = true;
  audio.score = timeline(song);
  drawOverview(audio.score);
  if (restart && audio.playing) audio.seek(audio.time);
  if (markers[1] > audio.score.duration) mark();
  roll?.refresh();
  sync();
  clearTimeout(draftTimer);
  draftTimer = setTimeout(saveDraft, 430);
}

function restore(stack, other) {
  if (!stack.length || audio.recording) return;
  other.push(song);
  song = stack.pop();
  roll.clear();
  changed();
}

function setSong(next, time = 0, editor = false) {
  if (audio.recording) input.stop();
  saveDraft();
  audio.pause();
  if (stage) stage.liveView = false;
  endIntro();
  song = next;
  audio.score = timeline(song);
  drawOverview(audio.score);
  audio.seek(clamp(time, 0, audio.score.duration));
  history.length = future.length = 0;
  mark();
  show();
  roll?.reset();
  view(editor);
  sync();
}

async function selectSong(info, play = false, start = 0) {
  if (audio.recording) return toast(tr("Finish recording first"));
  const request = ++loading;
  const response = await fetch("./midi/" + info.id + ".mid");
  if (!response.ok) throw Error(info.title + " · " + response.status);
  const next = readMidi(await response.arrayBuffer(), info);
  if (request !== loading) return;
  setSong(next, start, editing);
  if (play) await toggle();
}

function switchSong(direction, play = audio.playing) {
  if (audio.recording) return toast(tr("Finish recording first"));
  const i = library.findIndex((p) => p.id === song?.id);
  selectSong(library[(i + direction + library.length) % library.length], play).catch(error);
}

function libraryUI() {
  $("songs").replaceChildren();
  for (const [i, piece] of library.entries()) {
    const b = button(
      $("songs"),
      tr(piece.title),
      () => selectSong(piece, audio.playing).catch(error),
      piece.composer,
    );
    b.dataset.no = String(i + 1).padStart(2, "0");
    active(b, song?.id === piece.id);
  }
  $("share").hidden = !song?.id || rack.index < 0 || !!song.edited;
  const draft = get("draft", null);
  $("recover").hidden = !draft;
  if (draft) {
    $("recover").textContent = tr("Restore draft") + " · " + draft.title;
    icon($("recover"), "History");
    click("recover", () => setSong(draft, 0, true));
  }
}

function view(value) {
  editing = !stage || value;
  show();
  active($("edit"), editing);
  active($("performance"), !editing);
  $("editor").hidden = !editing;
  $("stage").hidden = editing;
  document.body.classList.toggle("editing", editing);
  if (editing) roll?.resize(true);
  else stage?.resize();
}

async function open(file) {
  if (!file) return;
  try {
    if (/\.kotone$/i.test(file.name)) {
      if (file.size > 128 * 1024 * 1024) throw Error("Instrument too large");
      await rack.change(-1, undefined, await readInstrument(await file.arrayBuffer()));
      show("instrument");
    } else if (/\.midi?$/i.test(file.name)) {
      if (audio.recording) return toast(tr("Finish recording first"));
      const info = { title: file.name.replace(/\.midi?$/i, ""), composer: tr("Local MIDI") };
      const next = readMidi(await file.arrayBuffer(), info);
      ++loading;
      setSong(next, 0, editing);
    } else toast(tr("Choose a MIDI or .kotone file"));
  } catch (e) {
    error(e);
  }
}

function download() {
  if (audio.recording) return toast(tr("Finish recording first"));
  const link = element("a");
  link.href = URL.createObjectURL(new Blob([writeMidi(song)], { type: "audio/midi" }));
  link.download = song.title.replace(/[\\/:*?"<>|]/g, "-") + ".mid";
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 5000);
}

// A miniature piano roll doubles as the seek surface. Draw it only when
// the score changes, so moving the playhead never repaints thousands of notes.
function drawOverview(score) {
  const canvas = $("overview");
  const ctx = canvas.getContext("2d");
  const { width, height } = canvas;
  ctx.clearRect(0, 0, width, height);
  if (!score.duration || !score.notes.length) return;
  let lo = 127,
    hi = 0;
  for (const note of score.notes) {
    lo = Math.min(lo, note.key);
    hi = Math.max(hi, note.key);
  }
  const dx = width / score.duration;
  const dy = (height - 5) / Math.max(12, hi - lo);
  const trackColors = score.trackColors;
  for (const { on, off, key, velocity, track } of score.notes) {
    ctx.fillStyle = trackColors?.get(track) ?? "#aac5ff";
    ctx.globalAlpha = 0.36 + velocity / 205;
    const y = (height - 5) / 2 + ((hi + lo) / 2 - key) * dy;
    ctx.fillRect(on * dx, y, Math.max(3, (off - on) * dx), 5);
  }
}

function readout(time) {
  const { score } = audio;
  const tick = score.ticks(time);
  const meter = at(score.meters, tick);
  const tempo = at(score.tempos, time, "sec");
  const delta = tick - meter.tick;
  const bar = meter.bar + Math.floor(delta / meter.length);
  const beat = 1 + Math.floor(((delta % meter.length) * meter.numerator) / meter.length);
  const bpm = Math.round((60 * audio.speed) / (tempo.rate * song.ppq));
  const progress = scrubbing ? +$("seek").value : clamp(time / Math.max(0.01, score.duration), 0, 1);
  if (!scrubbing) range($("seek"), progress);
  $("edgeProgress").style.transform = "scaleX(" + progress + ")";
  for (const [id, value] of [
    ["elapsed", displayTime(time)],
    ["bar", String(bar).padStart(3, "0")],
    ["beat", String(beat).padStart(2, "0")],
    ["signature", meter.numerator + "/" + meter.denominator],
    ["bpm", String(bpm)],
  ]) {
    if ($(id).textContent !== value) $(id).textContent = value;
  }
}

function frame(ms) {
  const now = ms / 1000,
    time = audio.visualTime;
  const levels = audio.measure();
  $("meter").firstElementChild.style.height = Math.min(100, Math.sqrt(levels.peak) * 126) + "%";
  $("meter").firstElementChild.style.background = levels.peak > 0.98 ? "#ff858b" : "";
  if (audio.score) {
    readout(time);
    if (audio.recording) $("recStatus").textContent = "● REC  " + clock(time);
    if (editing) roll.frame(time);
    else stage?.frame(now, audio, waiting);
  }
  requestAnimationFrame(frame);
}

function bind() {
  for (const el of all("[data-panel]"))
    el.onclick = () => {
      if (el.id === "record" && audio.recording) return input.stop();
      show(panel === el.dataset.panel ? "" : el.dataset.panel);
    };
  click("close", () => show());
  click("performance", () => view(false));
  click("edit", () => view(true));
  click("play", toggle);
  click("next", () => switchSong(1));
  click("prev", () => switchSong(-1));
  click("mute", () => {
    prefs.muted = !prefs.muted;
    volume();
  });
  $("volume").oninput = (e) => {
    prefs.volume = +e.target.value;
    prefs.volumeSet = true;
    prefs.muted = false;
    volume();
  };
  $("rate").oninput = (e) => setSpeed(+e.target.value);
  for (const v of [0.5, 0.75, 1, 1.25, 1.5, 2]) button($("speeds"), v + "×", () => setSpeed(v));
  setSpeed(1);
  click("setA", () => mark(0));
  click("setB", () => mark(1));
  click("clearLoop", () => mark());
  click("undo", () => restore(history, future));
  click("redo", () => restore(future, history));
  for (const id of ["new", "empty"])
    click(id, () => {
      ++loading;
      setSong(blank(tr("Untitled")), 0, true);
    });
  for (const id of ["openMidi", "import"]) click(id, () => $("midi").click());
  for (const id of ["export", "saveMidi"]) click(id, download);
  click("openPack", () => $("pack").click());
  for (const el of [$("midi"), $("pack")])
    el.onchange = () => {
      open(el.files[0]);
      el.value = "";
    };
  $("seek").onpointerdown = (e) => {
    if (audio.recording) return;
    e.currentTarget.setPointerCapture(e.pointerId);
    scrubbing = true;
    wake();
  };
  $("seek").oninput = (e) => {
    if (audio.recording) return;
    range(e.target);
    if (stage) stage.liveView = false;
    audio.seek(+e.target.value * audio.score.duration);
    roll.follow();
  };
  $("seek").onlostpointercapture = $("seek").onchange = () => {
    scrubbing = false;
    wake();
  };
  $("language").onchange = (e) => {
    prefs.language = e.target.value;
    localize();
  };
  $("quality").onchange = (e) => {
    prefs.quality = e.target.value;
    settings();
  };
  for (const id of ["reduce", "stable"])
    $(id).onchange = (e) => {
      prefs[id] = e.target.checked;
      settings();
      if (id === "stable") {
        if (stage) stage.liveView = false;
        if (prefs.stable) view(false);
      }
    };
  click("full", () =>
    (document.fullscreenElement
      ? document.exitFullscreen()
      : document.documentElement.requestFullscreen()
    ).catch(error),
  );
  $("full").hidden = $("full").disabled = !document.fullscreenEnabled;
  document.onfullscreenchange = () =>
    icon($("full"), document.fullscreenElement ? "Minimize" : "Maximize", "Fullscreen");
  click("share", async () => {
    const link = new URL(location.href);
    link.hash = new URLSearchParams({
      song: song.id,
      t: audio.time.toFixed(2),
      pack: rack.index,
      preset: rack.preset.id,
      controls: JSON.stringify(rack.values),
    });
    try {
      await navigator.clipboard.writeText(link.href);
      toast(tr("Link copied"));
    } catch {
      prompt(tr("Copy listening link"), link.href);
    }
  });
  document.addEventListener(
    "pointerdown",
    (e) => {
      autoplayPending = false;
      if (panel && !e.target.closest("#panel, [data-panel], footer")) {
        if (waiting && e.target === stage?.canvas) e.stopPropagation();
        show();
      }
      wake();
    },
    true,
  );
  document.addEventListener("pointermove", wake, { passive: true, capture: true });
  document.addEventListener("dragover", (e) => {
    e.preventDefault();
    $("drop").hidden = false;
  });
  document.addEventListener("dragleave", (e) => {
    if (!e.relatedTarget) $("drop").hidden = true;
  });
  document.addEventListener("drop", async (e) => {
    autoplayPending = false;
    e.preventDefault();
    $("drop").hidden = true;
    for (const file of e.dataTransfer.files) await open(file);
  });
  document.addEventListener("keydown", (e) => {
    autoplayPending = false;
    if (e.key === "Escape") return show();
    if (e.target.matches("select,input[type=number],input[type=text],[role=slider]")) return;
    if (e.ctrlKey || e.metaKey) {
      if (e.code === "KeyZ" || e.code === "KeyY") {
        e.preventDefault();
        $(e.shiftKey || e.code === "KeyY" ? "redo" : "undo").click();
      } else if (e.code === "KeyS") {
        e.preventDefault();
        download();
      } else if (e.code === "KeyA" && editing) {
        e.preventDefault();
        roll.all();
      }
      return;
    }
    if (e.repeat) return;
    if (e.code === "Space") {
      e.preventDefault();
      toggle();
    } else if (e.code === "KeyF" && !stage?.liveView && !prefs.stable && !audio.recording && panel !== "input")
      $("full").click();
    else if (editing && ["Delete", "Backspace"].includes(e.key)) roll.erase();
    else input.key(e);
  });
  window.addEventListener("pagehide", () => {
    if (audio.recording) input.stop();
    saveDraft();
  });
}

async function boot() {
  translate();
  const params = new URLSearchParams(location.hash.slice(1));
  const piece = library.find((p) => p.id === params.get("song")) || library[0];
  const index = instruments[+params.get("pack")] ? +params.get("pack") : 0;
  let values;
  try {
    values = JSON.parse(params.get("controls")) ?? {};
  } catch {
    values = {};
  }
  const ready = Promise.all([
    rack.prepare(index, params.get("preset"), values),
    selectSong(piece, false, Number(params.get("t")) || 0),
  ]);
  try {
    stage = new Stage($("space"));
    if (prefs.camera === "free" && prefs.pose) {
      for (const key of ["yaw", "pitch", "zoom", "aim"]) {
        if (Number.isFinite(prefs.pose[key])) stage[key] = prefs.pose[key];
      }
    }
  } catch (e) {
    console.warn(e);
    toast(tr("Open in a browser with WebGL 2"), 7000);
  }
  const app = {
    audio,
    rack,
    stage,
    get song() {
      return song;
    },
    startFromBackground() {
      if (waiting && !editing && !audio.playing && !audio.recording && input.pointers.size === 1) toggle();
    },
    checkpoint,
    changed,
    sync,
    show,
    setSong,
    get editing() {
      return editing;
    },
    settings,
    saveDraft,
    clearLoop: () => mark(),
  };
  rack.onChange = sync;
  roll = new Roll(app);
  input = new Input(app);
  bind();
  try {
    await ready;
  } catch (e) {
    autoplayPending = false;
    if (!song) setSong(blank(tr("Untitled")), 0, true);
    if (!rack.pack) await rack.prepare(1).catch(error);
    toast(e.message || String(e), 8000);
  }
  if (!stage) {
    $("performance").disabled = true;
    view(true);
  }
  localize();
  requestAnimationFrame(frame);
  void autoplay();
}

boot().catch(error);
