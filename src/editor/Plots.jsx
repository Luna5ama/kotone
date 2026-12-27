import { memo, useEffect, useId, useLayoutEffect, useMemo, useRef, useState } from "react";
import { useParamActions } from "./Interaction.jsx";
import { clamp, preResponse, eqBand, logX, frequency, hzText, warp, orders } from "./response.js";
import { t } from "./text.js";

const range = (n) => Array.from({ length: n }, (_, i) => i);
const fmt = (n) => +n.toFixed(2);
const signed = (n) => (n > 0 ? "+" : "") + fmt(n);
const ms = (n) => n >= 1000 ? fmt(n / 1000) + " s" : +n.toFixed(1) + " ms";
const mix = (a, b, u) => a + (b - a) * u;
const db = (n) => 20 * Math.log10(Math.max(n, 1e-5));
const bandColor = (i) => "var(--band" + i + ")";
const scaleLabel = (f) => f >= 1000 ? f / 1000 + "k" : f;
const divisions = [0, .125, 1/6, .25, .375, 1/3, .5, .75, 1, 1.5, 2, 4];

function line(n, sample) {
  let path = "";
  for (let i = 0; i <= n; i++) {
    const [x, y] = sample(i / n, i);
    path += (i ? "L" : "M") + fmt(x) + " " + fmt(y);
  }
  return path;
}

// Plot in CSS pixels. Changing the window dimensions changes the number of
// samples and tick spacing, never the text size, strokes or hit targets.
export function Plot({ className = "", label, children, ...props }) {
  const ref = useRef(null);
  const [size, resize] = useState(null);
  const id = useId();
  useLayoutEffect(() => {
    const update = () => {
      const width = ref.current.clientWidth, height = ref.current.clientHeight;
      if (width && height) resize({ width, height });
    };
    update();
    const observer = new ResizeObserver(update);
    observer.observe(ref.current);
    return () => observer.disconnect();
  }, []);
  return (
    <svg className={"kr-plot " + className} ref={ref} aria-label={label} {...props}>
      <defs>
        <linearGradient id={id} x1="0" x2="0" y1="0" y2="1">
          <stop offset="0%" stopColor="var(--accent)" stopOpacity=".32" />
          <stop offset="100%" stopColor="var(--accent)" stopOpacity=".015" />
        </linearGradient>
      </defs>
      {size && children({ ...size, fill: "url(#" + id + ")" })}
    </svg>
  );
}

function Grid({ left, right, top, bottom, xs, ys, labelGap = 10 }) {
  return (
    <g className="kr-grid">
      {xs.map(([x, label], i) => (
        <g key={i}>
          <path d={"M" + x + " " + top + "V" + bottom} />
          {label != null && <text x={x} y={bottom + 18} textAnchor="middle">{label}</text>}
        </g>
      ))}
      {ys.map(([y, label, strong], i) => (
        <g key={i}>
          <path className={strong ? "kr-zero" : ""} d={"M" + left + " " + y + "H" + right} />
          <text x={left - labelGap} y={y + 4} textAnchor="end">{label}</text>
        </g>
      ))}
    </g>
  );
}
function freqTicks(left, right) {
  const width = right - left;
  const ticks = width < 380 ? [20, 100, 500, 2000, 10000, 20000] :
    [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000];
  return ticks.map((f) => [left + width * logX(f), scaleLabel(f)]);
}
function useMonitor(paint) {
  const onFrame = useRef(paint);
  onFrame.current = paint;
  useEffect(() => {
    let timeout;
    const receive = ({ data }) => {
      if (data.type !== "monitor" && data.type !== "park") return;
      clearTimeout(timeout);
      onFrame.current(data);
      if (data.bins?.length) timeout = setTimeout(() => onFrame.current({}), 260);
    };
    const bridge = window.chrome.webview;
    bridge.addEventListener("message", receive);
    return () => {
      clearTimeout(timeout);
      bridge.removeEventListener("message", receive);
    };
  }, []);
}

export function OutputMeter() {
  const left = useRef(null), right = useRef(null);
  const levels = useRef([-60, -60]);
  useMonitor((data) => {
    [left, right].forEach(({ current }, i) => {
      const peak = i ? data.right : data.left;
      const value = peak ? Math.max(db(peak), levels.current[i] - 3.5) : -60;
      levels.current[i] = value;
      current.style.setProperty("--meter", clamp(1 + value / 60));
      current.dataset.clip = value >= 0;
    });
  });
  return <div className="kr-out" title={t("Stereo output")}>
    <i ref={left} /><i ref={right} />
  </div>;
}

function Spectrum({ left, right, top, bottom }) {
  const area = useRef(null), trace = useRef(null);
  const smooth = useRef([]);
  const id = useId();
  useMonitor(({ bins }) => {
    if (!bins?.length) {
      smooth.current = [];
      trace.current.removeAttribute("d");
      area.current.removeAttribute("d");
      return;
    }
    const path = line(bins.length - 1, (x, i) => {
      const level = smooth.current[i] = Math.max(bins[i], (smooth.current[i] ?? -100) - 2);
      return [mix(left, right, x), mix(bottom, top, clamp((level + 84) / 84))];
    });
    area.current.setAttribute("d", path + "V" + bottom + "H" + left + "Z");
    trace.current.setAttribute("d", path);
  });
  return <>
    <defs>
      <linearGradient id={id} x1="0" x2="0" y1="0" y2="1">
        <stop stopColor="var(--spectrum)" stopOpacity=".42" />
        <stop offset="1" stopColor="var(--spectrum)" stopOpacity=".04" />
      </linearGradient>
    </defs>
    <path ref={area} fill={"url(#" + id + ")"} />
    <path ref={trace} stroke="var(--spectrum)" opacity=".85" fill="none" />
  </>;
}

export const OutputPlot = memo(function OutputPlot() {
  return <Plot className="kr-output-plot" label={t("Output spectrum")}>
    {({ width, height }) => {
      const left = 46, right = width - 28, top = 16, bottom = height - 28;
      return <>
        <Grid {...{ left, right, top, bottom }} xs={freqTicks(left, right)}
          ys={[0, -24, -48, -72].map((v) => [mix(top, bottom, -v / 84), v])} />
        <Spectrum {...{ left, right, top, bottom }} />
      </>;
    }}
  </Plot>;
});

function eqSize(width, height) {
  const left = 50, right = width - 29, top = 19, bottom = height - 29;
  const mid = (top + bottom) / 2, scale = (bottom - top) / 48;
  const x = (f) => left + (right - left) * logX(f);
  const y = (v) => mid - v * scale;
  return { left, right, top, bottom, mid, scale, x, y };
}

function EqNode({ band, i, selected, select, set, link, drag, x, y, reset, v }) {
  const { id, cut, hz, gain, off, type } = band;
  const actions = useParamActions({
    target: { param: id + "Freq" }, link: () => link(id + "Freq"), reset,
  });
  const node = useRef(null);
  useEffect(() => {
    const el = node.current;
    const wheel = (e) => {
      if (type === 5) return;
      e.preventDefault();
      select(i);
      const sign = Math.sign(-e.deltaY);
      if (cut && (e.shiftKey || band.order === 1))
        set({ [id + "Slope"]: clamp(v[id + "Slope"] + sign, 0, orders.length - 1) });
      else
        set({ [id + "Q"]: +clamp(v[id + "Q"] * 2 ** (sign / 8), .15, 18).toFixed(3) });
    };
    el.addEventListener("wheel", wheel, { passive: false });
    return () => el.removeEventListener("wheel", wheel);
  }, [v, type, cut, band.order, id, i, select, set]);
  return (
    <g ref={node} data-node={i} data-active={selected} data-off={off} data-cut={cut}
      transform={"translate(" + x(hz) + " " + y(gain) + ")"}
      style={{ "--band": bandColor(i) }}
      onPointerDown={(e) => {
        if (e.button !== 0) return;
        select(i);
        if (type === 5) return;
        const svg = e.currentTarget.ownerSVGElement;
        svg.setPointerCapture(e.pointerId);
        drag.current = { id, cut, startX: e.clientX, startY: e.clientY, hz, gain };
      }}
      onDoubleClick={reset} {...actions}>
      <circle r="15" fill="transparent" />
      {selected && <circle r="14" className="kr-halo" />}
      <circle r="10" className="kr-point" />
      <text textAnchor="middle" y="4">{i}</text>
    </g>
  );
}

export function Equalizer({ v, set, defs, sr, link, controls }) {
  const [selected, select] = useState(1);
  const drag = useRef(null);
  const bands = useMemo(() => range(6).map((i) => eqBand(v, i + 1, sr)), [v, sr]);
  const current = bands[selected - 1];
  const move = (e) => {
    if (!drag.current) return;
    const { id, cut, startX, startY, hz, gain } = drag.current;
    const { left, right, scale } = eqSize(e.currentTarget.clientWidth, e.currentTarget.clientHeight);
    const dx = (e.clientX - startX) / (right - left);
    set({ [id + "Freq"]: Math.round(frequency(clamp(logX(hz) + dx))),
      ...(!cut && { [id + "Gain"]: +clamp(gain + (startY - e.clientY) / scale, -24, 24).toFixed(1) }) });
  };
  return (
    <div className="kr-equalizer" style={{ "--band": bandColor(selected) }}>
      <Plot className="kr-eq" label={t("EQ response and output spectrum")}
        onPointerMove={move} onLostPointerCapture={() => (drag.current = null)}>
        {({ width, height }) => {
          const { left, right, top, bottom, mid, x, y } = eqSize(width, height);
          const ticks = height < 222 ? [-24, -12, 0, 12, 24] : range(9).map((i) => i * 6 - 24);
          const count = Math.min(1600, Math.max(128, Math.ceil(right - left)));
          const samples = range(count + 1).map((i) => warp(frequency(i / count), sr));
          const response = (f) => line(count, (u, i) => [mix(left, right, u), y(clamp(f(samples[i]), -24, 24))]);
          const sum = response((w) => bands.reduce((s, band) => s + band.db(w), 0));
          const single = response(current.db);
          return <>
            <Grid {...{ left, right, top, bottom }} xs={freqTicks(left, right)}
              labelGap={18} ys={ticks.map((d) => [y(d), signed(d), d === 0])} />
            <Spectrum {...{ left, right, top, bottom }} />
            <path d={"M" + x(current.hz) + " " + top + "V" + bottom}
              stroke="var(--band)" strokeDasharray="3 4" opacity=".48" />
            <path d={single + "V" + mid + "H" + left + "Z"} fill="var(--band)" opacity=".18" />
            <path d={single} className="kr-trace" style={{ stroke: "var(--band)", strokeWidth: 1.2 }} />
            <path d={sum} className="kr-trace" />
            {bands.map((band, j) => (
              <EqNode key={band.id} {...{ band, x, y, select, set, link, drag, v }}
                i={j + 1} selected={j + 1 === selected} reset={() =>
                  set(Object.fromEntries(["Freq", "Gain", "Q", "Slope"].map((suffix) => {
                    const key = band.id + suffix;
                    return [key, defs[key].init];
                  })))} />
            ))}
          </>;
        }}
      </Plot>
      <div className="kr-bands">
        {bands.map((b, i) => (
          <button key={b.id} className="kr-band" data-active={selected === i + 1}
            aria-pressed={selected === i + 1} style={{ "--band": bandColor(i + 1) }}
            title={defs[b.id + "Type"].labels[b.type] + " · " + hzText(b.hz)}
            onClick={() => select(i + 1)}>
            <b>{i + 1}</b>
            <span>{hzText(b.hz)}</span>
            <small>{b.off ? "OFF" : b.cut ? b.order * 6 + " dB/oct" : signed(b.gain) + " dB"}</small>
          </button>
        ))}
      </div>
      {controls("EQ " + selected)}
    </div>
  );
}

function frame(width, height, left = 47, right = 32) {
  return { left, right: width - right, top: 18, bottom: height - 29 };
}
function points(bounds, xs, ys, xlabel, ylabel) {
  const { left, right, top, bottom } = bounds;
  return <Grid {...bounds}
    xs={xs.map((n) => [mix(left, right, n), xlabel(n)])}
    ys={ys.map((n) => [mix(bottom, top, n), ylabel(n), n === .5])} />;
}
const quarters = [0, .25, .5, .75, 1];
const ticks = (width) => width < 440 ? [0, .5, 1] : quarters;
const timeAxis = (x, duration) => ms(x * duration * 1000);

function ChorusPlot({ v, width, height }) {
  const bounds = frame(width, height, 54, 39);
  const { left, right, top, bottom } = bounds;
  const duration = clamp(1.5 / v.chRate, .32, 8);
  const scale = Math.max(10, Math.ceil((v.chDelay + 2 * v.depth + 2) / 5) * 5);
  const y = (n) => mix(bottom, top, n / scale);
  return <>
    {points(bounds, ticks(width), quarters, (x) => timeAxis(x, duration), (n) => fmt(n * scale))}
    <rect x={left} width={right - left} y={y(v.chDelay + v.depth * 2)}
      height={v.depth * 2 / scale * (bottom - top)} fill="var(--accent)" opacity=".045" />
    {range(v.voices).map((voice) => [1, 0].map((side) => {
      const phase = (u) => u * duration * v.chRate + voice / v.voices + side * v.width / 360;
      const delay = (u) => v.chDelay + v.depth * (1 + Math.sin(2 * Math.PI * phase(u)));
      return <path key={side} className="kr-trace"
        style={{ stroke: side ? "var(--mod)" : "var(--accent)", strokeWidth: voice ? 1.45 : 2.3 }}
        opacity={voice ? .46 : 1} strokeDasharray={side ? "5 3" : undefined}
        d={line(320, (u) => [mix(left, right, u), y(delay(u))])} />;
    }))}
  </>;
}

function DelayPlot({ v, time, width, height }) {
  const bounds = frame(width, height, 35, 38);
  const { left, right, top, bottom } = bounds;
  const mid = (top + bottom) * .5, size = (bottom - top) * .44;
  const count = width < 450 ? 4 : 8;
  // The same stereo crossfeed matrix as EchoUnit, for a unit mono impulse.
  const cross = v.ping / 100, gain = v.feedback / 100;
  let l = 1, r = 1 - cross;
  const step = (right - left) / count;
  const bar = clamp(step * .21, 5, 18);
  return <>
    <Grid {...bounds}
      xs={range(count + 1).map((i) => [left + step * i, i % 2 === 0 ? ms(time * i) : null])}
      ys={[[mid - size * .74, "L"], [mid, "", true], [mid + size * .74, "R"]]} />
    {range(count).map((i) => {
      const pair = [l, r];
      [l, r] = [mix(l, r, cross) * gain, mix(r, l, cross) * gain];
      const x = left + (i + 1) * step;
      return <g key={i}>
        {pair.map((level, ch) => {
          const amplitude = level * v.echoMix / 100;
          const h = size * clamp(1 + db(amplitude) / 60);
          const color = ch ? "var(--mod)" : "var(--accent)";
          if (h === 0) return null;
          const dy = ch ? 1 : -1;
          return <g key={ch}>
            <path d={"M" + x + " " + mid + "v" + (dy * h) + "q" + (step * .13) + " " +
              (-dy * h * .87) + " " + Math.min(step * .68, right - x + 12) + " " + (-dy * h) + "Z"}
              fill={color} opacity=".15" />
            <rect x={x - bar / 2} y={ch ? mid + 2 : mid - h - 2}
              width={bar} height={h} fill={color} rx="3" opacity={1 - i * .052} />
          </g>;
        })}
      </g>;
    })}
  </>;
}

function ReverbPlot({ v, width, height, fill }) {
  const bounds = frame(width, height, 47, 43);
  const { left, right, top, bottom } = bounds;
  const pre = v.pre * .001, onset = pre + v.room * .000297;
  const duration = onset + 1.2 * v.tail;
  const x = (s) => mix(left, right, s / duration);
  const y = (d) => mix(top, bottom, clamp(-d / 72));
  const tail = (s) => -60 * s / v.tail;
  const envelope = (factor) => line(220, (u) => {
    const s = (duration - onset) * u;
    return [x(onset + s), y(tail(s) * factor)];
  });
  const decay = envelope(1);
  const marker = x(onset + v.tail);
  const bars = 25 + Math.round(v.diffuse * 1.15);
  return <>
    {points(bounds, ticks(width), [0, 1/6, 1/3, .5, 2/3, 5/6, 1], (n) => timeAxis(n, duration),
      (n) => Math.round((n - 1) * 72))}
    <rect x={left} width={x(pre) - left} y={top} height={bottom - top} fill="var(--rail)" opacity=".4" />
    <path d={decay + "H" + x(onset) + "Z"} fill={fill} />
    {range(bars).map((i) => {
      const s = (i / bars) ** 1.35 * v.tail;
      const fluctuation = 2 + (Math.sin(i * 92.41) * .5 + .5) * (16 - v.diffuse * .1);
      return <path key={i} d={"M" + x(onset + s) + " " + y(tail(s) - fluctuation) + "V" + bottom}
        stroke="var(--accent)" opacity=".27" strokeWidth="1.5" />;
    })}
    <path className="kr-trace" d={decay} />
    <path className="kr-trace" style={{ stroke: "var(--mod)", strokeWidth: 1.6 }}
      d={envelope(1 + 1.8 * (1 - v.damp / 20000))} strokeDasharray="5 4" />
    <path stroke="var(--quiet)" opacity=".7" d={"M" + marker + " " + top + "V" + bottom} strokeDasharray="3 4" />
    <circle cx={marker} cy={y(-60)} r="4" fill="var(--accent)" />
    <text className="kr-annotation" x={marker - 9} y={top + 15} textAnchor="end">RT60 · {v.tail} s</text>
  </>;
}

function transfer(v, x) {
  switch (v.shape) {
    case 1: return clamp(x, -1, 1);
    case 2: return Math.tanh(x * (x > 0 ? 1.45 : .65));
    case 3: return 1 - Math.abs(x - 1 - 4 * Math.round((x - 1) / 4));
    case 4: return Math.sign(x) * Math.round(12 * clamp(Math.abs(x))) / 12;
    case 5: return x / Math.sqrt(1 + x * x);
    default: return Math.tanh(x);
  }
}
function DrivePlot({ v, width, height }) {
  const bounds = frame(width, height, 44, 23);
  const { left, right, top, bottom } = bounds;
  const gain = 10 ** (v.drive / 20), trim = 10 ** (v.trim / 20);
  const zero = transfer(v, v.bias);
  const curve = (x) => mix(x, (transfer(v, x * gain + v.bias) - zero) * trim, v.dirtMix / 100);
  const scale = Math.max(1, ...range(161).map((j) => Math.abs(curve(j / 80 - 1))));
  const y = (n) => mix(bottom, top, (n / scale + 1) / 2);
  return <>
    {points(bounds, quarters, quarters, (x) => signed(2 * x - 1), (n) => signed((2 * n - 1) * scale))}
    <path d={"M" + left + " " + y(-1) + "L" + right + " " + y(1)}
      stroke="var(--quiet)" opacity=".72" strokeDasharray="4 5" />
    <path className="kr-trace" d={line(v.shape === 3 ? 2048 : 600,
      (u) => [mix(left, right, u), y(curve(2 * u - 1))])} />
    <circle cx={(left + right) / 2} cy={y(0)} r="3.5" fill="var(--accent)" />
  </>;
}
function PrePlot({ v, sr, width, height }) {
  const bounds = frame(width, height, 39, 24);
  const { left, right, top, bottom } = bounds;
  const y = (n) => mix(top, bottom, clamp(-n / 36));
  const response = preResponse(v.lowCut, v.highCut, sr);
  const trace = line(320, (u) => [mix(left, right, u), y(response(frequency(u)))]);
  return <>
    <Grid {...bounds} xs={[20, 100, 1000, 10000, 20000].map((hz) =>
      [mix(left, right, logX(hz)), scaleLabel(hz)])} ys={[0, -12, -24, -36].map((n) => [y(n), n])} />
    <path d={trace + "V" + bottom + "H" + left + "Z"} fill="var(--mod)" opacity=".08" />
    <path className="kr-trace" style={{ stroke: "var(--mod)" }} d={trace} />
    {[v.lowCut, v.highCut].map((f, i) => <circle key={i} cx={mix(left, right, logX(f))} cy={y(response(f))}
      r="4" fill="var(--graph)" stroke="var(--mod)" strokeWidth="2" />)}
  </>;
}
function DecimatePlot({ v, width, height, sr }) {
  const bounds = frame(width, height);
  const { left, right, top, bottom } = bounds;
  const clock = Math.min(sr, v.decimateHz);
  const duration = clamp(24 / clock, .002, .5);
  const ticksPerView = clock * duration;
  const wave = (x) => .87 * Math.sin(4 * Math.PI * x);
  const path = (wet) => line(1120, (u) => {
    const sample = wave(Math.floor(u * ticksPerView) / ticksPerView);
    return [mix(left, right, u), mix(bottom, top, (1 + mix(wave(u), sample, wet)) / 2)];
  });
  return <>
    {points(bounds, ticks(width), quarters, (n) => timeAxis(n, duration), (n) => signed(n * 2 - 1))}
    <path className="kr-trace" d={path(0)} style={{ stroke: "var(--quiet)", strokeWidth: 1.25 }} strokeDasharray="5 4"/>
    <path className="kr-trace" d={path(v.decimateMix / 100)} />
  </>;
}

export function EffectPreview({ id, v, sr, tempo, defs }) {
  const time = v.division ? Math.min(4000, divisions[v.division] * 60000 / tempo) : v.time;
  const cut = (x, stop) => x === stop ? "OFF" : hzText(x);
  const graphs = {
    chorus: [ChorusPlot, t("Tap delay") + " · ms", v.voices + " × " + hzText(v.chRate)],
    delay: [DelayPlot, t("Stereo echoes"), ms(time) + " · " + fmt(v.feedback) + "%"],
    reverb: [ReverbPlot, t("Decay envelope") + " · dB", t("Pre-delay") + "  " + ms(v.pre)],
    decimate: [DecimatePlot, t("Sample and hold"), hzText(v.decimateHz) + " · " + fmt(v.decimateMix) + "%"],
    drive: [DrivePlot, t("Transfer curve"), defs.shape.labels[v.shape] + " · " + signed(v.drive) + " dB"],
    pre: [PrePlot, t("Pre-filter") + " · dB", cut(v.lowCut, 20) + "  /  " + cut(v.highCut, 20000)],
  };
  return <div className="kr-fx-charts" data-shape={id}>
    {(id === "drive" ? ["drive", "pre"] : [id]).map((key) => {
      const [Graph, name, summary] = graphs[key];
      return <div className="kr-display" key={key}>
        <div className="kr-caption">
          <span>{name}</span>
          {(key === "delay" || key === "chorus") && <span className="kr-legend">L <i>R</i></span>}
          {key === "reverb" && <span className="kr-legend">RT60 <i>{t("Damping")}</i></span>}
          <strong>{summary}</strong>
        </div>
        <Plot label={name}>{(bounds) => <Graph {...{ ...bounds, v, sr, time }} />}</Plot>
      </div>;
    })}
  </div>;
}
