import midi from "midi-file";

export const library = [
  ["liz_et3_short", "La Campanella · Short", "Franz Liszt", "liz_et3"],
  ["liz_et3", "La Campanella", "Franz Liszt"],
  ["liz_rhap02", "Hungarian Rhapsody No. 2", "Franz Liszt"],
  ["mond_1", "Moonlight · I. Adagio sostenuto", "Ludwig van Beethoven"],
  ["mond_2", "Moonlight · II. Allegretto", "Ludwig van Beethoven"],
  ["mond_3", "Moonlight · III. Presto agitato", "Ludwig van Beethoven"],
  ["elise", "Für Elise", "Ludwig van Beethoven"],
  ["deb_clai", "Clair de lune", "Claude Debussy"],
].map(([id, title, composer, excerptOf]) => ({ id, title, composer, excerptOf }));

export const clamp = (x, low, high) => Math.min(high, Math.max(low, x));
export const isBlack = (key) => [1, 3, 6, 8, 10].includes(key % 12);
export const clock = (s) => Math.floor(s / 60) + ":" + String(Math.floor(s % 60)).padStart(2, "0");

// Distinct colors assigned to active MIDI tracks when a score has multiple tracks.
export const trackPalette = [
  "#48a2ff",
  "#ff8a4c",
  "#42dcac",
  "#b47cff",
  "#ffd166",
  "#ff5c8a",
  "#41d3ea",
  "#a3e635",
];

export function trackColorMap(notes) {
  const tracks = [...new Set(notes.map((n) => n.track))].sort((a, b) => a - b);
  if (tracks.length <= 1) return null;
  const map = new Map();
  tracks.forEach((t, i) => map.set(t, trackPalette[i % trackPalette.length]));
  return map;
}

export function blank(title = "Untitled") {
  return { title, ppq: 480, format: 0, ends: [0], notes: [], events: [], edited: true };
}

const byTick = (a, b) => a.tick - b.tick;

export function readMidi(buffer, info) {
  const bytes = new Uint8Array(buffer);
  if (!bytes.length || bytes.length > 16 * 1024 ** 2) throw Error("Invalid MIDI file size");
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  for (let i = 0; i < bytes.length; ) {
    if (i + 8 > bytes.length) throw Error("Truncated MIDI header");
    i += 8 + view.getUint32(i + 4);
    if (i > bytes.length) throw Error("Truncated MIDI track");
  }
  const { header, tracks } = midi.parseMidi(bytes);
  if (!header.ticksPerBeat || header.format > 1 || !tracks.length || header.numTracks !== tracks.length)
    throw Error("Expected a standard MIDI file (type 0 or 1, PPQ)");
  const song = { ...info, ppq: header.ticksPerBeat, format: header.format, ends: [], notes: [], events: [] };
  tracks.forEach((events, track) => {
    const down = new Map();
    let tick = 0;
    for (const { deltaTime, ...event } of events) {
      if (deltaTime < 0 || tick > 0xfffffff) throw Error("Invalid MIDI time");
      tick += deltaTime;
      const { type, channel, noteNumber: key, velocity } = event;
      if (type === "noteOn" || type === "noteOff") {
        if (!(key >= 0 && key <= 127 && velocity >= 0 && velocity <= 127)) throw Error("Invalid note");
        const id = channel * 128 + key;
        if (!down.has(id)) down.set(id, []);
        if (type === "noteOn") {
          down.get(id).push({ tick, key, velocity, channel, track });
        } else {
          const note = down.get(id).shift();
          if (note) song.notes.push({ ...note, end: Math.max(tick, note.tick + 1), release: velocity });
        }
      } else if (type !== "endOfTrack") {
        if (event.data) event.data = Array.from(event.data);
        if (
          (type === "setTempo" && !event.microsecondsPerBeat) ||
          (type === "timeSignature" && (!event.numerator || event.denominator <= 0 || event.denominator > 128))
        )
          throw Error("Invalid MIDI timing");
        song.events.push({ ...event, track, tick });
      }
    }
    for (const stack of down.values())
      for (const n of stack) song.notes.push({ ...n, end: Math.max(tick, n.tick + song.ppq) });
    song.ends.push(tick);
  });
  song.notes.sort(byTick);
  song.events.sort(byTick);
  return song;
}

export function writeMidi(song) {
  const tracks = song.ends.map(() => []);
  for (const e of song.events) tracks[e.track].push(e);
  if (song.id && !song.events.some((e) => e.text?.includes("creativecommons.org/licenses/by-sa/3.0/de"))) {
    tracks[0].push({
      type: "text",
      text:
        "MIDI by Bernd Krueger http://www.piano-midi.de/ " +
        "CC BY-SA 3.0 DE https://creativecommons.org/licenses/by-sa/3.0/de/",
      tick: 0,
    });
  }
  if (song.id && song.edited && !song.events.some((e) => e.text?.includes("edited in Kotone"))) {
    tracks[0].push({ type: "text", text: "MIDI edited in Kotone", tick: 0 });
  }
  for (const { tick, end, key, velocity, channel, track, release } of song.notes) {
    const common = { noteNumber: key, channel };
    tracks[track].push(
      { ...common, tick, type: "noteOn", velocity },
      { ...common, tick: end, type: "noteOff", velocity: release ?? 0 },
    );
  }
  const output = tracks.map((track, i) => {
    track.sort((a, b) => byTick(a, b) || (b.type === "noteOff") - (a.type === "noteOff"));
    track.push({ tick: Math.max(track.at(-1)?.tick ?? 0, song.ends[i]), type: "endOfTrack" });
    let last = 0;
    return track.map((event) => {
      const deltaTime = event.tick - last;
      last = event.tick;
      return { ...event, deltaTime };
    });
  });
  return new Uint8Array(
    midi.writeMidi(
      { header: { format: song.format, ticksPerBeat: song.ppq }, tracks: output },
      { running: false },
    ),
  );
}

// Find the last applicable tempo, meter or controller point, including points at the boundary.
export function at(points, value, field = "tick") {
  let lo = 0,
    hi = points.length;
  while (lo < hi) {
    const mid = (lo + hi) >> 1;
    if (points[mid][field] <= value) lo = mid + 1;
    else hi = mid;
  }
  return points[lo - 1];
}

export function controller(e) {
  if (e.type === "pitchBend") return "bend";
  if (e.type === "controller") {
    if (e.controllerType === 64) return "sustain";
    if (e.controllerType === 1) return "modulation";
  }
}

export function controlPoint(type, tick, value, channel = 0, track = 0) {
  const event = { tick, value, channel, track };
  return type === "bend"
    ? { ...event, type: "pitchBend" }
    : { ...event, type: "controller", controllerType: type === "sustain" ? 64 : 1 };
}

export function timeline(song) {
  const { ppq } = song;
  const tempos = [{ tick: 0, sec: 0, rate: 0.5 / ppq }];
  const meters = [{ tick: 0, bar: 1, length: ppq * 4, numerator: 4, denominator: 4 }];
  function seconds(tick) {
    const p = at(tempos, Math.max(0, tick));
    return p.sec + (tick - p.tick) * p.rate;
  }
  function ticks(sec) {
    const p = at(tempos, Math.max(0, sec), "sec");
    return Math.max(0, Math.round(p.tick + (sec - p.sec) / p.rate));
  }
  const events = [],
    pedals = [];
  for (const e of song.events.toSorted(byTick)) {
    const { tick, numerator, denominator } = e;
    const sec = seconds(tick);
    if (e.type === "setTempo") {
      tempos.push({ tick, sec, rate: e.microsecondsPerBeat / (1e6 * ppq) });
      events.push({ sec, type: "tempo", value: 6e7 / e.microsecondsPerBeat });
    } else if (e.type === "timeSignature") {
      const prev = meters.at(-1);
      meters.push({
        tick,
        bar: prev.bar + Math.ceil((tick - prev.tick) / prev.length),
        length: (ppq * 4 * numerator) / denominator,
        numerator,
        denominator,
      });
    } else {
      const type = controller(e);
      if (!type) continue;
      const value = e.value / (type === "bend" ? 8192 : 127);
      const point = { sec, type, value };
      events.push(point);
      if (type === "sustain") pedals.push(point);
    }
  }
  const notes = song.notes
    .map((n) => {
      const on = seconds(n.tick),
        off = seconds(n.end);
      events.push(
        { sec: on, type: "on", key: n.key, value: n.velocity / 127 },
        { sec: off, type: "off", key: n.key, value: 0 },
      );
      return { ...n, on, off };
    })
    .sort((a, b) => a.on - b.on);
  events.sort((a, b) => a.sec - b.sec || (b.type === "off") - (a.type === "off"));
  const duration = Math.max(0, ...song.ends.map(seconds), events.at(-1)?.sec ?? 0);
  const trackColors = trackColorMap(notes);
  return { seconds, ticks, tempos, meters, events, notes, pedals, duration, trackColors };
}
