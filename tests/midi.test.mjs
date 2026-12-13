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

for (const [i, meta] of library.entries()) {
  test(meta.title + " preserves timing, tracks, note releases and copyright", () => {
    const bytes = readFileSync(new URL("../src/web/midi/" + meta.id + ".mid", import.meta.url));
    const original = readMidi(bytes, meta);
    const score = timeline(original);
    assert.equal(score.notes.length, [4144, 6760, 1144, 898, 6538, 1041, 1491][i]);
    if (!i) {
      assert.equal(score.pedals.length, 394);
      assert.equal(score.tempos.length, 1503);
      assert.equal(score.seconds(240), 0.375);
      assert.equal(at(score.meters, 0).denominator, 8);
      assert.equal(at(score.meters, 109440).numerator, 3);
    }
    assert.ok(score.duration > 100);
    for (const n of score.notes) assert.equal(score.ticks(n.on), n.tick);
    const exported = readMidi(writeMidi(original), meta);
    assert.deepEqual(exported.notes, original.notes);
    assert.deepEqual(timeline(exported).events, score.events);
    assert.ok(exported.events.some((e) => e.type === "copyrightNotice" && e.text.includes("Bernd")));
    assert.ok(exported.events.some((e) => e.text?.includes("CC BY-SA")));
  });
}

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
