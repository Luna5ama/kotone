import { test } from "node:test";
import assert from "node:assert/strict";
import { emitSparks, sparkLifetime } from "../src/web/particles.js";

function sample(level, age, duration = Infinity) {
  const points = [];
  const lights = {
    put(x, y, z, size, power, white) {
      if (power > 0.0001) points.push({ x, y, z, size, power, white });
    },
  };
  emitSparks(lights, level, 0, 0, 0, age, age - duration, 0.75, 480);
  return points;
}

test("long live and score notes keep producing new particles at every quality", () => {
  for (let level = 0; level < 4; level++) {
    for (const age of [1, 4, 60, 3600]) {
      const points = sample(level, age);
      assert.ok(points.length > 10 && points.length < 310);
      assert.ok(
        points.some((p) => Math.abs(p.z) < 0.25),
        "fresh emissions at contact",
      );
      assert.ok(
        points.some((p) => p.y > 1),
        "older sparks in flight",
      );
      assert.notDeepEqual(points, sample(level, age + 0.1));
      assert.deepEqual(points, sample(level, age, age + 1));
    }
  }
});

test("note-off stops new emissions while existing particles continue and fade", () => {
  const atRelease = sample(2, 4, 4);
  const after = sample(2, 4.3, 4);
  assert.ok(after.length && after.length < atRelease.length);
  assert.ok(after.every((p) => p.z < -0.5));
  for (const point of after) {
    const earlier = atRelease.find((p) => p.size === point.size);
    assert.ok(earlier && earlier.z > point.z);
  }
  assert.deepEqual(sample(2, 4 + sparkLifetime, 4), []);
});

test("a brief staccato still emits and seeking reproduces the same stream", () => {
  const points = sample(3, 0.14, 0.04);
  assert.ok(points.length > 0);
  sample(3, 23);
  assert.deepEqual(points, sample(3, 0.14, 0.04));
});
