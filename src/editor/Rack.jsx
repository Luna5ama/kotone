import { createContext, useContext, useState, useRef, useEffect } from "react";
import css from "./rack.css";

const zh = navigator.language.toLowerCase().startsWith("zh");
const tr = (en, cn) => (zh ? cn : en);
const tabs = ["Instrument", "Sequencer", "Effects", "Modulation"];
const titles = zh ? ["乐器", "琶音与滑奏", "效果链", "调制"] : tabs;
const fxNames = { chorus: "Chorus", drive: "Distortion", eq: "EQ", delay: "Delay", reverb: "Reverb" };
const groups = {
  Arp: "mode rate feel octaves length gate swing spread",
  Voice: "voice glide curve pitch level pan",
  Chorus: "chRate chDelay depth width voices chFeed chMix",
  Delay: "division time feedback ping echoLow echoHigh wow echoMix",
  Reverb: "room pre tail damp diffuse verbLow verbWidth verbMix",
  Distortion: "shape drive lowCut highCut bias tone trim dirtMix",
  "ENV 1": "attack decay sustain release",
  "ENV 2": "attack2 decay2 sustain2 release2",
  "LFO 1": "wave speed phase sync",
  "LFO 2": "wave2 speed2 phase2 sync2",
};
for (let i = 1; i <= 6; i++)
  groups["EQ " + i] = ["Type", "Freq", "Gain", "Q"].map((k) => "eq" + i + k).join(" ");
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
  Hz: "chRate echoLow echoHigh damp verbLow lowCut highCut tone speed Freq",
  dB: "drive trim level Gain",
  "°": "phase width",
  st: "pitch",
  s: "tail",
  "%": "swing gate spread pan chFeed chMix feedback ping echoMix room diffuse verbWidth verbMix dirtMix sustain",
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
    pos = norm(d, x),
    links = routes.filter((r) => r.to === id);
  const drag = useRef(null);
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
      onContextMenu={(e) => {
        e.preventDefault();
        link(id);
      }}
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
        <select aria-label={title} value={Math.round(x)} onChange={(e) => update(+e.target.value)}>
          {choices.map((label, i) => (
            <option key={i} value={d.min + i}>
              {label}
            </option>
          ))}
        </select>
      ) : (
        <>
          <svg
            className="kr-dial"
            viewBox="0 0 54 50"
            tabIndex={0}
            role="slider"
            aria-label={title}
            aria-valuenow={x}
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
              if (drag.current)
                move(drag.current[1] + (drag.current[0] - e.clientY) / (e.shiftKey ? 1100 : 130));
            }}
            onKeyDown={(e) => {
              if (["ArrowUp", "ArrowRight", "ArrowDown", "ArrowLeft"].includes(e.key)) {
                e.preventDefault();
                const sign = ["ArrowUp", "ArrowRight"].includes(e.key) ? 1 : -1;
                whole ? update(x + sign) : move(pos + sign * 0.01);
              }
            }}
          >
            <path d={arc(0, 1)} stroke="var(--rail)" />
            <path d={arc(0, pos)} stroke="var(--accent)" />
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
          <div className="kr-read">
            <input
              aria-label={title + " value"}
              type="number"
              key={x}
              defaultValue={+x.toPrecision(4)}
              onKeyDown={(e) => {
                if (e.key === "Enter") e.target.blur();
                if (e.key === "Escape") {
                  e.target.value = x;
                  e.target.blur();
                }
              }}
              onBlur={(e) => {
                const y = e.target.valueAsNumber;
                if (Number.isFinite(y) && y !== +x.toPrecision(4)) update(y);
                e.target.value = x;
              }}
            />
            {unit(id)}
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
        .filter((k) => !k.endsWith("Gain") || v[k.replace("Gain", "Type")] < 3)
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
const logX = (f) => Math.log(f / 20) / Math.log(1000);
function response(v, f, sr) {
  let sum = 0;
  for (let i = 1; i <= 6; i++) {
    const id = "eq" + i,
      type = v[id + "Type"],
      A = 10 ** (v[id + "Gain"] / 40);
    if (type === 5) continue;
    let k = 1 / v[id + "Q"],
      g = Math.tan(Math.PI * Math.min(0.48, v[id + "Freq"] / sr)),
      a = 1,
      b = 0,
      c = 0;
    if (type === 0) {
      k /= A;
      b = k * (A * A - 1);
    }
    if (type === 1) {
      g /= Math.sqrt(A);
      b = k * (A - 1);
      c = A * A - 1;
    }
    if (type === 2) {
      g *= Math.sqrt(A);
      a = A * A;
      b = k * (1 - A) * A;
      c = 1 - A * A;
    }
    if (type === 3) {
      c = -clamp((v[id + "Freq"] - 20) / 5);
      b = k * c;
    }
    if (type === 4) {
      c = clamp((20000 - v[id + "Freq"]) / 4000);
      a = 1 - c;
    }
    const x = Math.tan(Math.PI * Math.min(0.499, f / sr)) / g,
      re = 1 - x * x;
    sum +=
      10 *
      Math.log10(Math.max(1e-12, ((a * re + c) ** 2 + ((a * k + b) * x) ** 2) / (re * re + (k * x) ** 2)));
  }
  return sum;
}
function Equalizer() {
  const { v, set, sr } = useContext(ctx);
  const [band, select] = useState(1);
  const drag = useRef(null);
  return (
    <>
      <svg
        className="kr-plot kr-eq"
        viewBox="0 0 520 190"
        onPointerMove={(e) => {
          if (!drag.current) return;
          const pt = new DOMPoint(e.clientX, e.clientY).matrixTransform(
            e.currentTarget.getScreenCTM().inverse(),
          );
          const id = "eq" + drag.current;
          set({
            [id + "Freq"]: Math.round(20 * 1000 ** clamp((pt.x - 22) / 476)),
            ...(v[id + "Type"] < 3 && { [id + "Gain"]: +clamp((90 - pt.y) / 3, -24, 24).toFixed(1) }),
          });
        }}
        onLostPointerCapture={() => (drag.current = null)}
      >
        {[50, 100, 200, 500, 1000, 2000, 5000, 10000].map((f) => (
          <g key={f} transform={"translate(" + (22 + 476 * logX(f)) + " 0)"}>
            <path d="M0 8V166" />
            <text y={182} textAnchor="middle">
              {f >= 1000 ? f / 1000 + "k" : f}
            </text>
          </g>
        ))}
        {[-24, -12, 0, 12, 24].map((db) => (
          <g key={db} transform={"translate(0 " + (90 - 3 * db) + ")"}>
            <path d="M22 0H508" />
            <text x="2" y="4">
              {db}
            </text>
          </g>
        ))}
        <polyline
          points={range(477)
            .map((i) => [22 + i, 90 - clamp(response(v, 20 * 1000 ** (i / 476), sr), -30, 30) * 3].join(","))
            .join(" ")}
        />
        {range(6).map((i) => {
          const id = "eq" + (i + 1);
          return (
            <g
              key={id}
              data-node={i + 1}
              data-active={band === i + 1}
              transform={
                "translate(" +
                (22 + 476 * logX(v[id + "Freq"])) +
                " " +
                (90 - 3 * (v[id + "Type"] < 3 ? v[id + "Gain"] : 0)) +
                ")"
              }
              onPointerDown={(e) => {
                drag.current = i + 1;
                select(i + 1);
                e.currentTarget.ownerSVGElement.setPointerCapture(e.pointerId);
              }}
            >
              <circle r="10" />
              <text textAnchor="middle" y="4">
                {i + 1}
              </text>
            </g>
          );
        })}
      </svg>
      <div className="kr-row">
        {range(6).map((i) => (
          <button data-active={band === i + 1} key={i} onClick={() => select(i + 1)}>
            {i + 1}
          </button>
        ))}
      </div>
      <Group id={"EQ " + band} />
    </>
  );
}
function Plot({ lines }) {
  return (
    <svg className="kr-plot" viewBox="0 0 480 116" preserveAspectRatio="none">
      <path d="M0 58H480 M120 0V116 M240 0V116 M360 0V116" />
      {lines.map((line, i) => (
        <polyline
          key={i}
          style={{ opacity: 1 - i / Math.max(2, lines.length) }}
          points={range(481)
            .map((k) => k + "," + (58 - 48 * line(k / 480)))
            .join(" ")}
        />
      ))}
    </svg>
  );
}
function Shape({ id }) {
  const { v } = useContext(ctx);
  if (id === "chorus")
    return (
      <Plot
        lines={range(v.voices).map(
          (i) => (x) => 0.05 * v.depth * Math.sin(6.283 * (x * v.chRate + i / v.voices)) + 0.08 * i - 0.2,
        )}
      />
    );
  if (id === "delay")
    return (
      <Plot
        lines={[
          (x) =>
            (v.feedback / 100) ** Math.floor(x * 8) *
            Math.exp(-10 * ((x * 8) % 1)) *
            (Math.floor(x * 8) % 2 ? 1 - (2 * v.ping) / 100 : 1),
        ]}
      />
    );
  if (id === "reverb")
    return (
      <Plot
        lines={[1, -1].map(
          (s) => (x) =>
            x < v.pre / 4000
              ? 0
              : s * Math.exp((-6.908 * (4 * x - v.pre / 1000)) / v.tail) * (0.7 + 0.3 * Math.sin(1321 * x)),
        )}
      />
    );
  return (
    <Plot
      lines={[
        (x) => {
          const y = (2 * x - 1) * 10 ** (v.drive / 20) + v.bias;
          return [
            Math.tanh(y),
            clamp(y, -1, 1),
            Math.tanh(y * (y > 0 ? 1.45 : 0.65)),
            1 - Math.abs(y - 1 - 4 * Math.round((y - 1) / 4)),
            Math.round(12 * clamp(y, -1, 1)) / 12,
            y / Math.sqrt(1 + y * y),
          ][v.shape];
        },
      ]}
    />
  );
}
function Effects() {
  const { rack, edit } = useContext(ctx);
  const [selected, select] = useState("drive");
  const [over, hover] = useState(null);
  const target = (e) => document.elementFromPoint(e.clientX, e.clientY)?.closest("[data-fx]")?.dataset.fx;
  const order = rack.order || ["drive", "chorus", "eq", "delay", "reverb"];
  const enabled = rack.enabled || {};
  const move = (id, index) => {
    if (!order.includes(id) || index < 0 || index >= order.length) return;
    const next = order.filter((k) => k !== id);
    next.splice(index, 0, id);
    edit({ order: next });
  };
  return (
    <div className="kr-fx">
      <div className="kr-chain">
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
              ⠿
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
              ⏻
            </button>
            <button className="kr-name" onClick={() => select(k)}>
              {fxNames[k]}
            </button>
            <div>
              <button disabled={!i} onClick={() => move(k, i - 1)}>
                ↑
              </button>
              <button disabled={i === 4} onClick={() => move(k, i + 1)}>
                ↓
              </button>
            </div>
          </div>
        ))}
        <small>{tr("Drag to reorder", "拖动模块调整顺序")}</small>
        <button
          className="kr-protect"
          data-active={!!rack.protect}
          aria-pressed={!!rack.protect}
          onClick={() => edit({ protect: !rack.protect })}
        >
          {tr("Output soft clip", "输出软限幅")} · {rack.protect ? "ON" : "OFF"}
        </button>
      </div>
      <div className="kr-section">
        <div className="kr-row">
          <strong>{fxNames[selected]}</strong>
          <small>{enabled[selected] ? "ON" : "BYPASS"}</small>
        </div>
        {selected === "eq" ? (
          <Equalizer />
        ) : (
          <>
            <Shape id={selected} />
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
      <Plot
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
    <Plot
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
  const targets = (
    <>
      <optgroup label={titles[0]}>
        {controls.map((c) => (
          <option key={c.identity} value={"@" + c.identity}>
            {c.name}
          </option>
        ))}
      </optgroup>
      {Object.entries(groups).map(([group, keys]) => (
        <optgroup key={group} label={group}>
          {keys.split(" ").map((k) => (
            <option key={k} value={k}>
              {group + " · " + name(k)}
            </option>
          ))}
        </optgroup>
      ))}
    </>
  );
  const dormant = (k) =>
    k.startsWith("@") &&
    !controls.some((c) => "@" + c.identity === k) && (
      <option value={k}>
        {tr("Inactive", "休眠")} · {k.slice(1, 42)}
      </option>
    );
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
            "Use + above any dial or right-click an instrument control to assign a source.",
            "点旋钮名称旁的 + 或右击乐器参数，即可分配调制源。",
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
              <select aria-label="Source" value={r.from} onChange={(e) => update({ from: e.target.value })}>
                {schema.sources.map((k) => (
                  <option key={k} value={k}>
                    {k.length === 1 ? "Step " + k : k}
                  </option>
                ))}
                {dormant(r.from)}
                {targets}
              </select>{" "}
              →
              <select aria-label="Target" value={r.to} onChange={(e) => update({ to: e.target.value })}>
                {dormant(r.to)}
                {targets}
              </select>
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
      if (data.type !== "cursor" || data.rev !== rev) return;
      setStep(data.step);
      live.current = data.live || {};
      paint();
    };
    window.chrome.webview.addEventListener("message", receive);
    return () => window.chrome.webview.removeEventListener("message", receive);
  }, [rev]);
  const edit = (patch) => {
    const next = { ...rack, ...patch };
    save(next);
    send("rack", { rev, rack: next });
  };
  const set = (patch) => edit({ params: { ...rack.params, ...patch } });
  const defs = Object.fromEntries(schema.defs.map((d) => [d.id, d]));
  const v = { ...Object.fromEntries(schema.defs.map((d) => [d.id, d.init])), ...rack.params };
  const routes = rack.routes || [];
  const switchTo = (i) => {
    ask(false);
    open(i);
    main.current.scrollTop = 0;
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
        sr: state.rate || 48000,
      }}
    >
      <style>{css}</style>
      <nav className="kr-tabs kr">
        {titles.map((t, i) => (
          <button key={t} data-tab={tabs[i]} data-active={i === tab} onClick={() => switchTo(i)}>
            {t}
            {i === 3 && routes.length ? " · " + routes.length : ""}
          </button>
        ))}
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
            {confirm ? tr("Reset all?", "确认清空？") : "↺"}
          </button>
        )}
      </nav>
      <main className={scroll} ref={main}>
        {tab === 0 ? (
          children(link, routes)
        ) : (
          <div className="kr">{tab === 1 ? <Sequence /> : tab === 2 ? <Effects /> : <Modulation />}</div>
        )}
      </main>
    </ctx.Provider>
  );
}
