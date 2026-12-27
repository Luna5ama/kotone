import { createContext, useContext, useState, useRef, useEffect, useMemo } from "react";
import { Choice, useParamActions } from "./Interaction.jsx";
import { EffectPreview, Equalizer, OutputMeter, OutputPlot, Plot } from "./Plots.jsx";
import {
  ArrowCounterclockwiseRegular, ChevronDownRegular, ChevronUpRegular, PowerRegular,
  MusicNote2Regular, OptionsRegular, DataLineRegular, DataHistogramRegular,
} from "@fluentui/react-icons";
import css from "./rack.css";

const zh = navigator.language.toLowerCase().startsWith("zh");
const tr = (en, cn) => (zh ? cn : en);
const tabs = ["Instrument", "Sequencer", "Effects", "Modulation"];
const titles = zh ? ["乐器", "琶音与滑奏", "效果链", "调制"] : tabs;
const tabIcons = [MusicNote2Regular, DataHistogramRegular, OptionsRegular, DataLineRegular];
const fxNames = {
  chorus: "Chorus", drive: "Distortion", decimate: "Decimate", eq: "EQ", delay: "Delay", reverb: "Reverb",
};
const groups = {
  Arp: "mode rate feel octaves length gate swing spread",
  Voice: "voice glide curve pitch level pan",
  Chorus: "chRate chDelay depth width voices chFeed chMix",
  Delay: "division time feedback ping echoLow echoHigh wow echoMix",
  Reverb: "room pre tail damp diffuse verbLow verbWidth verbMix",
  Distortion: "shape drive lowCut highCut bias tone trim dirtMix",
  Decimate: "decimateHz decimateMix",
  "ENV 1": "attack decay sustain release",
  "ENV 2": "attack2 decay2 sustain2 release2",
  "LFO 1": "wave speed phase sync",
  "LFO 2": "wave2 speed2 phase2 sync2",
};
for (let i = 1; i <= 6; i++)
  groups["EQ " + i] = ["Type", "Freq", "Gain", "Q", "Slope"].map((k) => "eq" + i + k).join(" ");
const labels = {
  mode: "Pattern",
  rate: "Rate",
  feel: "Feel",
  octaves: "Octaves",
  length: "Steps",
  gate: "Gate",
  swing: "Swing",
  spread: "Spread",
  voice: "Voicing",
  glide: "Glide",
  curve: "Curve",
  pitch: "Pitch",
  level: "Level",
  pan: "Pan",
  chRate: "Rate",
  chDelay: "Delay",
  depth: "Depth",
  width: "Stereo",
  voices: "Voices",
  chFeed: "Feedback",
  chMix: "Mix",
  division: "Sync",
  time: "Time",
  feedback: "Feedback",
  ping: "Ping pong",
  echoLow: "Lo cut",
  echoHigh: "Hi cut",
  wow: "Wow",
  echoMix: "Mix",
  room: "Size",
  pre: "Pre-delay",
  tail: "Decay",
  damp: "Damping",
  diffuse: "Diffusion",
  verbLow: "Lo cut",
  verbWidth: "Stereo",
  verbMix: "Mix",
  shape: "Shape",
  drive: "Drive",
  lowCut: "Pre low cut",
  highCut: "Pre high cut",
  bias: "Bias",
  tone: "Tone",
  trim: "Output",
  dirtMix: "Mix",
  decimateHz: "Clock",
  decimateMix: "Mix",
  attack: "Attack",
  decay: "Decay",
  sustain: "Sustain",
  release: "Release",
  wave: "Shape",
  speed: "Rate",
  phase: "Phase",
  sync: "Sync",
};
const units = {
  ms: "glide chDelay depth time wow pre attack decay release",
  Hz: "chRate echoLow echoHigh damp verbLow lowCut highCut tone decimateHz speed Freq",
  dB: "drive trim level Gain",
  "°": "phase width",
  st: "pitch",
  s: "tail",
  "%": "swing gate spread pan chFeed chMix feedback ping echoMix room diffuse verbWidth verbMix dirtMix decimateMix sustain",
};
const short = (id) => id.replace(/^eq\d/, "").replace(/2$/, "");
const name = (id) => labels[short(id)] || short(id);
const unit = (id) => Object.keys(units).find((u) => units[u].split(" ").includes(short(id))) || "";
const clamp = (v, a = 0, b = 1) => Math.min(b, Math.max(a, v));
const range = (n) => Array.from({ length: n }, (_, i) => i);
const ctx = createContext(null);
const norm = (d, x) =>
  d.log ? Math.log(x / d.min) / Math.log(d.max / d.min) : (x - d.min) / (d.max - d.min);
const point = (x, r = 20) => [
  27 + r * Math.sin((x * 1.5 - 0.75) * Math.PI),
  27 - r * Math.cos((x * 1.5 - 0.75) * Math.PI),
];
const arc = (a, b, r = 20) =>
  "M" + point(a, r) + " A" + r + " " + r + " 0 " + (b - a > 2 / 3 ? 1 : 0) + " 1 " + point(b, r);

function Param({ id }) {
  const { defs, v, set, link, routes } = useContext(ctx);
  const inactive =
    (id === "time" && v.division) || (id === "speed" && v.sync) || (id === "speed2" && v.sync2);
  const d = defs[id],
    x = v[id],
    pos = clamp(norm(d, x)),
    links = routes.filter((r) => r.to === id);
  const drag = useRef(null);
  const [draft, setDraft] = useState(null);
  const original = useRef(null);
  const whole = ["length", "voices"].includes(id);
  const update = (y) => {
    const patch = { [id]: clamp(whole ? Math.round(y) : +y.toPrecision(5), d.min, d.max) };
    if (inactive) patch[id === "time" ? "division" : id === "speed" ? "sync" : "sync2"] = 0;
    set(patch);
  };
  const move = (y) =>
    update(d.log ? d.min * (d.max / d.min) ** clamp(y) : d.min + clamp(y) * (d.max - d.min));
  let choices = d.labels;
  if (!zh && id === "mode")
    choices = ["Off", "Up", "Down", "Up/down", "Down/up", "Played", "Random", "Chord"];
  if (!zh && id === "feel") choices = ["Straight", "Dotted", "Triplet"];
  const title = name(id);
  const actions = useParamActions({ target: { param: id }, reset: () => update(d.init), link: () => link(id) });
  const zero = d.min < 0 && d.max > 0 ? norm(d, 0) : 0;
  const off = ((["lowCut", "verbLow", "echoLow"].includes(id) ||
    (id.endsWith("Freq") && v[id.replace("Freq", "Type")] === 3)) && x === d.min) ||
    ((["highCut", "echoHigh", "tone"].includes(id) ||
    (id.endsWith("Freq") && v[id.replace("Freq", "Type")] === 4)) && x === d.max);
  const amount = links.reduce(
    ([a, b], r) => [
      a + r.offset - (r.direction === 0 ? 0 : r.depth),
      b + r.offset + (r.direction === 1 ? 0 : r.depth),
    ],
    [pos, pos],
  );
  return (
    <div
      className="kr-param"
      data-param={id}
      data-sync={!!inactive}
      title={
        inactive ? tr("Select Free in Sync to use this dial", "将 Sync 切到 Free 后使用此旋钮") : undefined
      }
      {...actions}
    >
      <button
        className="kr-link"
        data-active={links.length > 0}
        title={tr("Assign modulation", "连接调制")}
        onClick={() => link(id)}
      >
        {title} <span>{links.length || "+"}</span>
      </button>
      {choices.length ? (
        <Choice label={title} value={Math.round(x)} onChange={(value) => update(+value)}
          options={choices.map((label, i) => ({ value: d.min + i, label }))} />
      ) : (
        <>
          <svg
            className="kr-dial"
            viewBox="0 0 54 50"
            tabIndex={0}
            role="slider"
            aria-label={title}
            aria-valuenow={x}
            aria-valuetext={off ? "Off" : x + " " + unit(id)}
            aria-valuemin={d.min}
            aria-valuemax={d.max}
            onDoubleClick={() => update(d.init)}
            onPointerDown={(e) => {
              if (e.button === 0) {
                e.currentTarget.setPointerCapture(e.pointerId);
                drag.current = [e.clientY, pos];
              }
            }}
            onPointerUp={() => (drag.current = null)}
            onLostPointerCapture={() => (drag.current = null)}
            onPointerMove={(e) => {
              if (drag.current) {
                const [y, start] = drag.current;
                const next = clamp(start + (y - e.clientY) / (e.shiftKey ? 1100 : 150));
                drag.current = [e.clientY, next];
                move(next);
              }
            }}
            onKeyDown={(e) => {
              if (e.key === "Home" || e.key === "End") {
                e.preventDefault();
                update(e.key === "Home" ? d.min : d.max);
              } else if (["ArrowUp", "ArrowRight", "ArrowDown", "ArrowLeft"].includes(e.key)) {
                e.preventDefault();
                const sign = ["ArrowUp", "ArrowRight"].includes(e.key) ? 1 : -1;
                whole ? update(x + sign) : move(pos + sign * (e.shiftKey ? 0.001 : 0.01));
              }
            }}
          >
            <path d={arc(0, 1)} stroke="var(--rail)" />
            {pos !== zero && <path d={arc(Math.min(zero, pos), Math.max(zero, pos))} stroke="var(--accent)" />}
            {links.length > 0 && (
              <path
                d={arc(clamp(amount[0]), clamp(amount[1]), 25)}
                stroke="var(--mod)"
                style={{ strokeWidth: 2 }}
              />
            )}
            <circle cx="27" cy="27" r="16" fill="var(--face)" stroke="var(--rail)" />
            <path d={"M" + point(pos, 9) + "L" + point(pos, 15)} stroke="currentColor" />
          </svg>
          <div className="kr-read" data-off={off} title={off ? tr("Filter bypassed", "滤波器已旁通") : undefined}>
            <input
              aria-label={title + " value"}
              type="number"
              step="any"
              value={draft ?? +x.toPrecision(5)}
              onFocus={(e) => {
                original.current = +x.toPrecision(5);
                setDraft(String(original.current));
                e.target.select();
              }}
              onChange={(e) => setDraft(e.target.value)}
              onKeyDown={(e) => {
                if (e.key === "Enter") e.target.blur();
                if (e.key === "Escape") {
                  e.target.value = "";
                  e.target.blur();
                }
              }}
              onBlur={(e) => {
                const y = e.target.valueAsNumber;
                // A host automation update during focus must survive a click
                // away from an input that was never edited.
                if (Number.isFinite(y) && y !== original.current) update(y);
                setDraft(null);
              }}
            />
            <span>{unit(id)}</span>
            {off && <b>OFF</b>}
          </div>
          {links.length > 0 && <span className="kr-meter" data-meter={id} />}
        </>
      )}
    </div>
  );
}
function Group({ id }) {
  const { v } = useContext(ctx);
  return (
    <div className="kr-controls">
      {groups[id]
        .split(" ")
        .filter((k) => {
          if (!k.startsWith("eq")) return true;
          const type = v[k.slice(0, 3) + "Type"];
          if (k.endsWith("Type")) return true;
          if (type === 5) return false;
          if (k.endsWith("Gain")) return type < 3;
          if (k.endsWith("Slope")) return type >= 3;
          return !k.endsWith("Q") || type < 3 || v[k.slice(0, 3) + "Slope"] !== 0;
        })
        .map((k) => (
          <Param key={k} id={k} />
        ))}
    </div>
  );
}
function Sequence() {
  const { v, rack, edit, step, link } = useContext(ctx);
  const [lane, choose] = useState("velocity"),
    [page, jump] = useState(0);
  const length = Math.round(v.length),
    pages = Math.ceil(length / 16),
    offset = 16 * Math.min(page, pages - 1);
  const steps = rack.steps || [];
  const update = (i, values) => {
    const next = Array.from({ length: Math.max(i + 1, steps.length) }, (_, k) => steps[k] || {});
    next[i] = { ...next[i], ...values };
    edit({ steps: next });
  };
  const pitch = lane === "pitch",
    isGate = lane === "gate",
    max = pitch ? 36 : isGate ? 200 : 100,
    min = pitch ? -36 : isGate ? 1 : 0;
  const init = isGate || lane === "velocity" ? 1 : 0;
  const lanes = ["velocity", "pitch", "gate", "A", "B", "C", "D"];
  return (
    <>
      <div className="kr-section">
        <Group id="Arp" />
        <div className="kr-row kr-lanes">
          {lanes.map((x, i) => (
            <button key={x} data-active={lane === x} onClick={() => choose(x)}>
              {["Velocity", "Pitch", "Gate"][i] || x}
            </button>
          ))}
          {lane.length === 1 && <button onClick={() => link("level", lane)}>＋ {tr("Route", "连接")}</button>}
          <span style={{ flex: 1 }} />
          {pages > 1 && (
            <>
              <button disabled={!offset} onClick={() => jump(offset / 16 - 1)}>
                ‹
              </button>
              {1 + offset / 16} / {pages}
              <button disabled={offset + 16 >= length} onClick={() => jump(offset / 16 + 1)}>
                ›
              </button>
            </>
          )}
        </div>
        <div className="kr-steps" style={{ "--columns": Math.min(16, length - offset) }}>
          {range(16).map((k) => {
            const i = k + offset,
              s = steps[i] || {},
              x = Math.round((s[lane] ?? init) * (pitch ? 1 : 100));
            return (
              <div
                key={k}
                data-step={i}
                data-playing={i === step}
                data-off={s.on === false}
                hidden={i >= length}
              >
                <button aria-pressed={s.on !== false} onClick={() => update(i, { on: s.on === false })}>
                  {i + 1}
                </button>
                <div className="kr-bar" onDoubleClick={() => update(i, { [lane]: init })}>
                  <div
                    style={{
                      bottom: (pitch ? Math.min(50, 50 + (x / 72) * 100) : 0) + "%",
                      height: (Math.abs(x) / (pitch ? 72 : max)) * 100 + "%",
                    }}
                  />
                  <input
                    type="range"
                    min={min}
                    max={max}
                    value={x}
                    aria-label={lane + " " + (i + 1)}
                    onChange={(e) => update(i, { [lane]: +e.target.value / (pitch ? 1 : 100) })}
                  />
                </div>
                <span>{x}</span>
              </div>
            );
          })}
        </div>
      </div>
      <div className="kr-section kr-voice">
        <svg viewBox="0 0 126 66">
          <path
            d={
              "M0 57H15" +
              range(61)
                .map((i) => "L" + (15 + 1.6 * i) + " " + (57 - 48 * (i / 60) ** (2 ** (v.curve * 3))))
                .join("") +
              "H126"
            }
          />
        </svg>
        <Group id="Voice" />
      </div>
    </>
  );
}
function SourceGraph({ lines }) {
  return (
    <Plot className="kr-source-plot">
      {({ width, height }) => {
        const x = (u) => 15 + u * (width - 30);
        const y = (v) => height / 2 - (height / 2 - 16) * v;
        return <>
          <g className="kr-grid">
            <path d={"M15 " + y(0) + "H" + x(1)} />
            {[.25, .5, .75].map((u) => <path key={u} d={"M" + x(u) + " 12V" + (height - 12)} />)}
          </g>
          {lines.map((line, i) => (
            <polyline key={i} className="kr-trace" points={range(481)
              .map((k) => x(k / 480) + "," + y(line(k / 480))).join(" ")} />
          ))}
        </>;
      }}
    </Plot>
  );
}
function chainOrder(rack) {
  const saved = rack.order || ["drive", "chorus", "decimate", "eq", "delay", "reverb"];
  return saved.includes("decimate") ? saved : [...saved, "decimate"];
}
function Effects({ selected, select }) {
  const { rack, edit, v, defs, sr, tempo, set, link } = useContext(ctx);
  const order = chainOrder(rack);
  const enabled = rack.enabled || {};
  const [over, hover] = useState(null);
  const target = (e) => document.elementFromPoint(e.clientX, e.clientY)?.closest("[data-fx]")?.dataset.fx;
  const move = (id, index) => {
    if (!order.includes(id) || index < 0 || index >= order.length) return;
    const next = order.filter((k) => k !== id);
    next.splice(index, 0, id);
    edit({ order: next });
  };
  return (
    <div className="kr-fx">
      <div className="kr-chain">
        <div className="kr-chain-title">
          <strong>{tr("Signal chain", "信号链")}</strong>
          <small>{tr("Drag to reorder", "拖动排序")}</small>
        </div>
        {order.map((k, i) => (
          <div key={k} data-fx={k} className="kr-row" data-active={selected === k} data-over={over === k}>
            <span
              className="kr-grip"
              title={tr("Drag to reorder", "拖动调整顺序")}
              onPointerDown={(e) => {
                if (e.button === 0) e.currentTarget.setPointerCapture(e.pointerId);
              }}
              onPointerMove={(e) => {
                if (e.currentTarget.hasPointerCapture(e.pointerId)) hover(target(e));
              }}
              onLostPointerCapture={() => hover(null)}
              onPointerUp={(e) => {
                if (e.currentTarget.hasPointerCapture(e.pointerId)) move(k, order.indexOf(target(e)));
              }}
            >
              <svg width="14" height="20" aria-hidden="true">
                {range(6).map((p) => <circle key={p} cx={4 + p % 2 * 5} cy={5 + Math.floor(p / 2) * 5} r="1.3" />)}
              </svg>
            </span>
            <button
              className="kr-power"
              aria-label={fxNames[k] + " On"}
              aria-pressed={!!enabled[k]}
              onClick={() => {
                select(k);
                edit({ enabled: { ...enabled, [k]: !enabled[k] } });
              }}
            >
              <PowerRegular />
            </button>
            <button className="kr-name" onClick={() => select(k)}>
              {fxNames[k]}
            </button>
            <div className="kr-arrows">
              <button aria-label={tr("Move up", "上移")} disabled={!i} onClick={() => move(k, i - 1)}>
                <ChevronUpRegular />
              </button>
              <button aria-label={tr("Move down", "下移")} disabled={i === order.length - 1} onClick={() => move(k, i + 1)}>
                <ChevronDownRegular />
              </button>
            </div>
          </div>
        ))}
        <button
          className="kr-protect"
          data-active={!!rack.protect}
          aria-pressed={!!rack.protect}
          onClick={() => edit({ protect: !rack.protect })}
        >
          {tr("Output soft clip", "输出软限幅")} <i />
        </button>
      </div>
      <div className="kr-section kr-unit" data-unit={selected}>
        <div className="kr-row kr-unit-head">
          <strong>{fxNames[selected]}</strong>
          <button className="kr-bypass" aria-pressed={!!enabled[selected]}
            onClick={() => edit({ enabled: { ...enabled, [selected]: !enabled[selected] } })}>
            {enabled[selected] ? "ON" : "BYPASS"}
          </button>
          {selected === "eq" && <small>{tr("Output spectrum", "输出频谱")} · dB</small>}
        </div>
        {selected === "eq" ? (
          <Equalizer {...{ v, defs, sr, set, link }} controls={(id) => <Group id={id} />} />
        ) : (
          <>
            <EffectPreview {...{ v, sr, tempo, defs }} id={selected} />
            <Group id={fxNames[selected]} />
          </>
        )}
      </div>
    </div>
  );
}

function SourcePlot({ source }) {
  const { v } = useContext(ctx);
  const suffix = source.endsWith("2") ? "2" : "";
  const get = (id) => v[id + suffix];
  if (source.startsWith("ENV")) {
    const a = get("attack"),
      d = get("decay"),
      r = get("release"),
      s = get("sustain") * 0.01;
    return (
      <SourceGraph
        lines={[
          (x) => {
            const t = x * (a + d + r + 500);
            const value =
              t < a
                ? t / a
                : t < a + d
                  ? 1 - ((1 - s) * (t - a)) / d
                  : t < a + d + 500
                    ? s
                    : s * (1 - (t - a - d - 500) / r);
            return value * 2 - 1;
          },
        ]}
      />
    );
  }
  return (
    <SourceGraph
      lines={[
        (x) => {
          const p = (x * 2 + get("phase") / 360) % 1;
          return [
            Math.sin(2 * Math.PI * p),
            1 - 2 * Math.abs(2 * p - 1),
            2 * p - 1,
            1 - 2 * p,
            p < 0.5 ? 1 : -1,
          ][get("wave")];
        },
      ]}
    />
  );
}
function Modulation() {
  const { routes, edit, controls, schema, source, select, link } = useContext(ctx);
  const targets = useMemo(() => [
    ...controls.map((c) => ({ group: titles[0], value: "@" + c.identity, label: c.name })),
    ...Object.entries(groups).flatMap(([group, keys]) =>
      keys.split(" ").map((k) => ({ group, value: k, label: group + " · " + name(k) }))),
  ], [controls]);
  const inputs = useMemo(() => [
    ...schema.sources.map((k) => ({ value: k, label: k.length === 1 ? "Step " + k : k })), ...targets,
  ], [schema, targets]);
  const options = (list, k) => k.startsWith("@") && !list.some((o) => o.value === k)
    ? [{ value: k, label: tr("Inactive", "休眠") + " · " + k.slice(1, 42) }, ...list] : list;
  return (
    <>
      <div className="kr-section">
        <div className="kr-row">
          {schema.sources.slice(0, 4).map((s) => (
            <button key={s} data-active={source === s} onClick={() => select(s)}>
              {s}
            </button>
          ))}
          <span style={{ flex: 1 }} />
          <button disabled={routes.length >= 128} onClick={() => link("level", source)}>
            ＋ {tr("Route", "添加连接")}
          </button>
        </div>
        <div className="kr-mod">
          <SourcePlot source={source} />
          <Group id={source} />
        </div>
      </div>
      {!routes.length && (
        <p>
          {tr(
            "Middle-click a control or select + to assign a source. Right-click for host automation.",
            "中键点击参数或点名称旁的 + 添加调制。右键打开宿主参数菜单。",
          )}
        </p>
      )}
      {routes.length >= 128 && <p>{tr("All 128 routes are in use.", "已用满 128 条连接。")}</p>}
      {routes.map((r, i) => {
        const update = (patch) =>
          edit({ routes: routes.map((old, j) => (j === i ? { ...old, ...patch } : old)) });
        return (
          <div className="kr-route kr-section" data-route={i} key={i}>
            <div className="kr-row">
              <Choice wide label="Source" value={r.from} options={options(inputs, r.from)}
                onChange={(from) => update({ from })} />
              →
              <Choice wide label="Target" value={r.to} options={options(targets, r.to)}
                onChange={(to) => update({ to })} />
              <button aria-label="Remove" onClick={() => edit({ routes: routes.filter((_, j) => i !== j) })}>
                ×
              </button>
            </div>
            <div className="kr-row">
              {["＋", "−", "±"].map((sign, j) => (
                <button key={sign} data-active={j === r.direction} onClick={() => update({ direction: j })}>
                  {sign}
                </button>
              ))}
              {["depth", "offset"].map((k) => (
                <label key={k}>
                  {k === "depth" ? tr("Depth", "深度") : tr("Offset", "偏移")}
                  <input
                    type="range"
                    aria-label={k}
                    min={k === "depth" ? 0 : -100}
                    max="100"
                    value={Math.round(r[k] * 100)}
                    onChange={(e) => update({ [k]: +e.target.value / 100 })}
                  />
                  <output>{Math.round(r[k] * 100)}%</output>
                </label>
              ))}
            </div>
          </div>
        );
      })}
    </>
  );
}

export function Studio({ state, send, children, scroll }) {
  const { schema, controls, rev } = state;
  const [rack, save] = useState(state.rack),
    [tab, open] = useState(0),
    [step, setStep] = useState(-1);
  const [source, select] = useState("ENV 1");
  const order = chainOrder(rack);
  const [effect, selectEffect] = useState(() => order.find((k) => rack.enabled?.[k]) || order[0]);
  const [clock, setClock] = useState({ tempo: state.tempo, rate: state.rate });
  useEffect(() => {
    save(state.rack);
    setClock({ tempo: state.tempo, rate: state.rate });
  }, [state.rack, state.tempo, state.rate]);
  const [confirm, ask] = useState(false);
  useEffect(() => {
    if (confirm) {
      const t = setTimeout(() => ask(false), 3000);
      return () => clearTimeout(t);
    }
  }, [confirm]);
  const main = useRef(null);
  const live = useRef({});
  const paint = () => {
    for (const el of main.current?.querySelectorAll("[data-meter]") || []) {
      const value = live.current[el.dataset.meter];
      el.hidden = value == null;
      if (value != null) el.style.setProperty("--position", value);
    }
  };
  useEffect(paint);
  useEffect(() => {
    const receive = ({ data }) => {
      if (data.rev !== rev) return;
      if (data.type === "rackValues") {
        setClock({ tempo: data.tempo, rate: data.rate });
        if (data.params)
          save((old) => ({ ...old, params: { ...old.params, ...data.params } }));
        return;
      }
      if (data.type !== "cursor") return;
      setStep(data.step);
      live.current = data.live || {};
      paint();
    };
    window.chrome.webview.addEventListener("message", receive);
    return () => window.chrome.webview.removeEventListener("message", receive);
  }, [rev]);
  const edit = (patch) => {
    save((old) => ({ ...old, ...patch }));
    send("rackEdit", { rev, patch });
  };
  const set = (params) => {
    save((old) => ({ ...old, params: { ...old.params, ...params } }));
    send("rackParams", { rev, params });
  };
  const defs = useMemo(() => Object.fromEntries(schema.defs.map((d) => [d.id, d])), [schema]);
  const v = useMemo(() => ({
    ...Object.fromEntries(schema.defs.map((d) => [d.id, d.init])), ...rack.params,
  }), [schema, rack.params]);
  const routes = rack.routes || [];
  const switchTo = (i) => {
    ask(false);
    open(i);
    main.current.scrollTop = 0;
  };
  const showEffect = (id) => {
    selectEffect(id);
    switchTo(2);
  };
  const link = (to, from = source) => {
    if (routes.length < 128)
      edit({
        routes: [{ from, to, direction: from.startsWith("LFO") ? 2 : 0, depth: 0.25, offset: 0 }, ...routes],
      });
    switchTo(3);
  };
  return (
    <ctx.Provider
      value={{
        defs,
        v,
        rack,
        edit,
        set,
        step,
        link,
        controls,
        schema,
        routes,
        source,
        select,
        sr: clock.rate || 48000,
        tempo: clock.tempo || 120,
      }}
    >
      <style>{css}</style>
      <nav className="kr-tabs kr">
        {titles.map((t, i) => {
          const Icon = tabIcons[i];
          return <button key={t} data-tab={tabs[i]} data-active={i === tab} aria-pressed={i === tab} onClick={() => switchTo(i)}>
            <Icon />{t}
            {i === 3 && routes.length ? <span>{routes.length}</span> : null}
          </button>;
        })}
        <div className="kr-status">
          <span>{+(clock.rate / 1000).toFixed(2)} kHz</span>
          <span>{+clock.tempo.toFixed(2)} BPM</span>
          <OutputMeter />
        </div>
        {tab !== 0 && (
          <button
            className="kr-clear"
            title={tr("Reset the entire rack", "清空共用序列、调制和效果")}
            onClick={() => {
              if (!confirm) return ask(true);
              save({});
              send("rack", { rev, rack: {} });
              ask(false);
            }}
          >
            {confirm ? tr("Reset all?", "确认清空？") : <ArrowCounterclockwiseRegular />}
          </button>
        )}
      </nav>
      <main className={scroll} ref={main}>
        {tab === 0 ? (
          <>
            {children(link, routes)}
            <div className="kr kr-overview">
              <div className="kr-display">
                <div className="kr-caption"><span>{tr("Output spectrum", "输出频谱")}</span><strong>dBFS</strong></div>
                <OutputPlot />
              </div>
              <div className="kr-quick">
                {order.map((id) => <button key={id} data-on={!!rack.enabled?.[id]} onClick={() => showEffect(id)}>
                  <i />{fxNames[id]}
                </button>)}
              </div>
            </div>
          </>
        ) : (
          <div className="kr">{tab === 1 ? <Sequence /> : tab === 2 ?
            <Effects selected={effect} select={selectEffect} /> : <Modulation />}</div>
        )}
      </main>
    </ctx.Provider>
  );
}
