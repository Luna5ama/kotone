// Reconstruct only the live portion of the stream. Score notes use score time so
// a seek, a loop and a dropped frame all land on the same particles. Live keys
// use the monotonic input clock even while the sequencer is stopped.
export const sparkLifetime = 1.15;

export function noise(i) {
  const v = Math.sin(i * 12.9898 + 78.233) * 43758.54;
  return v - Math.floor(v);
}

export function emitSparks(lights, level, x, y, z, age, sinceRelease, velocity, seed, color = null) {
  const rate = [50, 105, 185, 260][level];
  const first = Math.max(0, Math.ceil((age - sparkLifetime) * rate));
  // Birth times are strictly before note-off, including exact interval boundaries.
  const last = Math.ceil((age - Math.max(0, sinceRelease)) * rate - 1e-7) - 1;
  for (let i = first; i <= last; i++) {
    const s = seed * 271 + i * 11;
    const birth = i / rate;
    const t = age - birth;
    const life = t / (sparkLifetime * (0.52 + 0.48 * noise(s)));
    if (life >= 1) continue;

    // A pair of curling filaments opening out from the point of contact.
    const side = i % 2 ? -1 : 1;
    const phase = seed + birth * 3.2 + side * 1.1;
    const spread = 0.52 + 1.1 * t;
    const dx = (noise(s + 1) - 0.5) * spread + t * (side * 1.27 + 0.68 * Math.sin(phase + t * 5));
    const dy = t * (2.6 + noise(s + 2) * 4.35 + velocity - 1.6 * t);
    const dz = -t * (2.3 + 3.1 * noise(s + 3) + 0.44 * Math.cos(phase + t * 4));
    const fade = Math.min(1, t * 13) * (1 - life * life) ** 2;
    const size = 0.085 + 0.13 * noise(s + 4) ** 2;
    const power = (0.44 + 0.67 * velocity) * (0.47 + 1.57 * noise(s + 5) ** 3) * fade;
    lights.put(x + dx, y + dy, z + dz, size, power, 0.15 + 0.65 * noise(s + 6), true, color);
  }
}
