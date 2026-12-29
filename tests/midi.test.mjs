import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import {
  library,
  timeline,
  at,
  controller,
  controlPoint,
  blank,
  readMidi,
  writeMidi,
} from "../src/web/midi.js";

const noteCounts = {
  liz_et3_short: 2053,
  liz_et3: 4144,
  liz_rhap02: 6760,
  mond_1: 1144,
  mond_2: 898,
  mond_3: 6538,
  elise: 1041,
  deb_clai: 1491,
};

function load(meta) {
  return readMidi(readFileSync(new URL("../src/web/midi/" + meta.id + ".mid", import.meta.url)), meta);
}

for (const meta of library) {
  test(meta.title + " preserves timing, tracks, note releases and copyright", () => {
    const original = load(meta);
    const score = timeline(original);
    assert.equal(score.notes.length, noteCounts[meta.id]);
    if (meta.id === "liz_et3") {
      assert.equal(score.pedals.length, 394);
      assert.equal(score.tempos.length, 1503);
      assert.equal(score.seconds(240), 0.375);
      assert.equal(at(score.meters, 0).denominator, 8);
      assert.equal(at(score.meters, 109440).numerator, 3);
    }
    if (!meta.excerptOf) assert.ok(score.duration > 100);
    for (const n of score.notes) assert.equal(score.ticks(n.on), n.tick);
    const exported = readMidi(writeMidi(original), meta);
    assert.deepEqual(exported.notes, original.notes);
    assert.deepEqual(timeline(exported).events, score.events);
    assert.ok(exported.events.some((e) => e.type === "copyrightNotice" && e.text.includes("Bernd")));
    assert.ok(exported.events.some((e) => e.text?.includes("CC BY-SA")));
  });
}

test("the opening piece joins intact phrases of La Campanella and lets the last chord decay", () => {
  const short = load(library[0]);
  assert.equal(short.excerptOf, "liz_et3");
  const full = load(library.find((item) => item.id === short.excerptOf));
  const { meters } = timeline(full);
  const tick = (bar) => {
    const m = at(meters, bar, "bar");
    return m.tick + (bar - m.bar) * m.length;
  };
  // Running status is a byte encoding choice and changes on export.
  const timing = (song) => song.events
    .filter((e) => e.type === "setTempo" || e.type === "timeSignature" || controller(e))
    .map(({ running, ...event }) => event);
  const originalTiming = timing(full);
  const expected = [], changes = [];
  let offset = 0;
  for (const [a, b] of [[1, 13], [96, 151]]) {
    const from = tick(a), to = tick(b), shift = offset - from;
    for (const note of full.notes) {
      if (note.tick < from || note.tick >= to) continue;
      assert.ok(note.end <= to);
      expected.push({ ...note, tick: note.tick + shift, end: note.end + shift });
    }
    for (const e of originalTiming) {
      if (e.tick >= from && e.tick < to) {
        changes.push({ ...e, tick: e.tick + shift });
      }
    }
    offset += to - from;
  }
  assert.deepEqual(short.notes, expected);
  assert.deepEqual(timing(short), changes);
  const score = timeline(short);
  assert.ok(Math.abs(score.duration - 107) < 0.01);
  assert.equal(score.pedals.at(-1).value, 0);
  assert.ok(score.duration - score.pedals.at(-1).sec > 2);
  const edited = readMidi(writeMidi({ ...short, edited: true }), {});
  assert.ok(edited.events.some((e) => e.text?.includes("Short edition by Kotone")));
  assert.ok(edited.events.some((e) => e.text?.includes("edited in Kotone")));
});

test("fresh MIDI has its own expression events and no library credit", () => {
  const song = blank();
  song.notes.push({ key: 62, tick: 480, end: 1440, track: 0, channel: 3, velocity: 92 });
  song.events.push(
    controlPoint("sustain", 121, 88),
    controlPoint("modulation", 360, 73),
    controlPoint("bend", 490, -2399),
  );
  const result = readMidi(writeMidi(song), {});
  assert.equal(result.events.length, 3);
  assert.deepEqual(result.events.map(controller), ["sustain", "modulation", "bend"]);
  assert.equal(result.events[2].value, -2399);
  assert.equal(result.notes[0].channel, 3);
  assert.equal(timeline(result).duration, 1.5);
});

test("truncated MIDI does not replace the current project", () => {
  assert.throws(() => readMidi(new Uint8Array([77, 84, 104, 100, 0, 0, 0, 6]), {}));
});

test("multi-track MIDI assigns distinct colors to active note tracks while single-track stays unmapped", () => {
  const single = blank();
  single.notes.push({ key: 60, tick: 0, end: 480, track: 0, channel: 0, velocity: 100 });
  assert.equal(timeline(single).trackColors, null);

  const multi = load(library.find((item) => item.id === "mond_1"));
  const colors = timeline(multi).trackColors;
  assert.equal(colors.size, 3);
  assert.equal(new Set(colors.values()).size, 3);
});
