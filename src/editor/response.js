// Follows the topology-preserving sections in Effects.h. Coefficients are
// evaluated once per band, then reused at every horizontal pixel.
export const clamp = (v, a = 0, b = 1) => Math.min(b, Math.max(a, v));
export const logX = (hz) => Math.log10(hz / 20) / 3;
export const frequency = (x) => 20 * 1000 ** x;
export const hzText = (x) => x >= 1000
  ? +(x / 1000).toFixed(2) + " kHz"
  : +x.toFixed(x < 10 ? 3 : 1) + " Hz";
export const warp = (f, sr) => Math.tan(Math.PI * Math.min(.499, f / sr));
export const orders = [1, 2, 3, 4, 5, 6, 8, 12, 16];
export function edgeWeight(hz, lowCut) {
  const t = clamp(lowCut ? (hz - 20) / 10 : (20000 - hz) / 4000);
  return t * t * (3 - 2 * t);
}
export function eqBand(v, i, sr) {
  const id = "eq" + i, type = v[id + "Type"], hz = v[id + "Freq"];
  const cut = type === 3 || type === 4;
  const gain = type < 3 ? v[id + "Gain"] : 0;
  const weight = cut ? edgeWeight(hz, type === 3) : 1;
  const off = type === 5 || weight === 0;
  const order = orders[v[id + "Slope"]];
  let g = Math.tan(Math.PI * Math.min(.48, hz / sr));
  const q = v[id + "Q"];
  if (off || (!cut && gain === 0))
    return { id, type, hz, gain, cut, off, order, db: () => 0 };
  if (cut) {
    const hp = type === 3;
    g = clamp(hp ? g * weight : g / weight, 1e-6, 1e4);
    const damping = Array.from({ length: Math.floor(order / 2) }, (_, j) => {
      const k = 2 * Math.sin(Math.PI * (2 * j + 1) / (2 * order));
      return j ? k : order === 2 ? 1 / q : k * Math.SQRT1_2 / q;
    });
    const db = (w) => {
      const x = hp ? g / w : w / g;
      const x2 = x * x, re2 = (1 - x2) ** 2;
      let den = order % 2 ? 1 + x2 : 1;
      for (const k of damping) den *= re2 + k * k * x2;
      return -10 * Math.log10(den);
    };
    return { id, type, hz, gain, cut, off, order, db };
  }
  const A = 10 ** (gain / 40);
  let k = 1 / q, a = 1, b, c = 0;
  if (type === 0) {
    k /= A;
    b = k * (A * A - 1);
  } else if (type === 1) {
    g /= Math.sqrt(A);
    b = k * (A - 1);
    c = A * A - 1;
  } else {
    g *= Math.sqrt(A);
    a = A * A;
    b = k * (1 - A) * A;
    c = 1 - A * A;
  }
  const db = (w) => {
    const x = w / g, re = 1 - x * x;
    return 10 * Math.log10(((a * re + c) ** 2 + ((a * k + b) * x) ** 2) / (re * re + (k * x) ** 2));
  };
  return { id, type, hz, gain, cut, off, order, db };
}

// A one-pole low pass with coefficient k has H = k / (1 - (1-k)z^-1).
// The pre high-pass subtracts the low-passed signal from the input.
export function preResponse(low, high, sr) {
  const a = 1 - Math.exp(-2 * Math.PI * low / sr);
  const b = 1 - edgeWeight(high, false) * Math.exp(-2 * Math.PI * high / sr);
  const mix = edgeWeight(low, true);
  return (hz) => {
    const s = 4 * Math.sin(Math.PI * Math.min(.5, hz / sr)) ** 2;
    const highPass = ((a * (1 - mix)) ** 2 + (1 - a * mix) * (1 - a) * s) / (a * a + (1 - a) * s);
    return 10 * Math.log10(Math.max(1e-10, highPass * b * b / (b * b + (1 - b) * s)));
  };
}
