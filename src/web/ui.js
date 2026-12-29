import {
  createElement,
  Library,
  AudioLines,
  Piano,
  SlidersHorizontal,
  Settings2,
  Github,
  FilePlus2,
  FolderOpen,
  Download,
  Undo2,
  Redo2,
  Trash2,
  Pencil,
  BoxSelect,
  Hand,
  ZoomOut,
  ZoomIn,
  CircleHelp,
  Volume2,
  VolumeX,
  Circle,
  SkipBack,
  Play,
  Pause,
  SkipForward,
  Repeat,
  Repeat1,
  ListMusic,
  KeyboardMusic,
  Video,
  Maximize,
  Minimize,
  X,
  Plus,
  History,
  Link,
  RotateCcw,
  Minus,
  Cable,
  OctagonX,
  Layers,
  Square,
} from "lucide";

const icons = {
  Library,
  AudioLines,
  Piano,
  SlidersHorizontal,
  Settings2,
  Github,
  FilePlus2,
  FolderOpen,
  Download,
  Undo2,
  Redo2,
  Trash2,
  Pencil,
  BoxSelect,
  Hand,
  ZoomOut,
  ZoomIn,
  CircleHelp,
  Volume2,
  VolumeX,
  Circle,
  SkipBack,
  Play,
  Pause,
  SkipForward,
  Repeat,
  Repeat1,
  ListMusic,
  KeyboardMusic,
  Video,
  Maximize,
  Minimize,
  X,
  Plus,
  History,
  Link,
  RotateCcw,
  Minus,
  Cable,
  OctagonX,
  Layers,
  Square,
};

const zh = {
  "Music library": "曲库",
  "La Campanella · Short": "La Campanella · 短版",
  Library: "曲库",
  Performance: "演奏",
  "Piano roll": "钢琴卷帘",
  Instrument: "乐器",
  Settings: "设置",
  "View Kotone on GitHub": "在 GitHub 上查看 Kotone 仓库",
  "New MIDI": "新建 MIDI",
  "Open MIDI": "打开 MIDI",
  "Export MIDI": "导出 MIDI",
  Undo: "撤销",
  Redo: "重做",
  "Delete selection": "删除选中",
  Draw: "绘制",
  Select: "选择",
  Pan: "平移",
  Snap: "吸附",
  Free: "自由",
  Expression: "控制轨",
  Velocity: "力度",
  Sustain: "延音踏板",
  Modulation: "调制",
  "Pitch bend": "弯音",
  "Zoom out": "缩小",
  "Zoom in": "放大",
  Shortcuts: "操作指南",
  Seek: "播放位置",
  Bar: "小节",
  Mute: "静音",
  Unmute: "取消静音",
  Volume: "音量",
  "Playback speed": "播放速度",
  Record: "录制",
  Previous: "上一首",
  Next: "下一首",
  Play: "播放",
  "Tap the background to play": "轻触空白处开始演奏",
  "Press Play to start audio": "点击播放按钮开始演奏",
  Pause: "暂停",
  Loop: "循环",
  "Play live": "实时演奏",
  Camera: "相机",
  Fullscreen: "全屏",
  Close: "关闭",
  "Copy listening link": "复制试听链接",
  "MIDI credits": "MIDI 来源与许可",
  "Open .kotone": "打开 .kotone",
  "Use trusted instruments only. Files stay on this device.": "请只打开可信乐器，文件在本机处理。",
  Preset: "预设",
  "Compare A / B": "对比 A / B",
  Reset: "复位",
  Language: "语言",
  Quality: "画质",
  "Reduce motion": "减少动态效果",
  "Light color": "发光颜色",
  "Licenses & credits": "许可与署名",
  "Drag to orbit · Scroll to zoom": "拖动旋转镜头 · 滚轮缩放",
  "Stable keyboard": "固定全键盘视角",
  Octave: "八度",
  Down: "降低",
  Up: "升高",
  "Z / X · Octave   Shift · Sustain": "Z / X 切换八度 · Shift 延音",
  "Connect MIDI keyboard": "连接 MIDI 键盘",
  "MIDI device": "MIDI 设备",
  "All notes off": "停止所有发声",
  "New recording": "新录音",
  Overdub: "叠录",
  "Click the red button again to finish recording.": "再次点击红色按钮结束录制。",
  Playback: "播放模式",
  Clear: "清除",
  "Set A and B at the current playhead.": "将进度拖到起点和终点，分别点击 A 和 B。",
  "Drop .kotone or MIDI here": "拖入 .kotone 或 MIDI 文件",
  Auto: "自动",
  Low: "低",
  Medium: "中",
  High: "高",
  Ultra: "极致",
  Cinematic: "电影运镜",
  Classic: "正俯视",
  "Low angle": "低视角",
  "Close-up": "特写",
  Orbit: "环绕",
  Off: "关闭",
  "Repeat one": "单曲循环",
  "Play all": "曲库连播",
  "Loading…": "正在加载…",
  "No MIDI inputs": "未找到 MIDI 输入设备",
  "Web MIDI unavailable": "当前浏览器不支持 Web MIDI",
  "Link copied": "已复制试听链接",
  "Restore draft": "恢复草稿",
  Untitled: "未命名",
  Recording: "录音",
  "Stop recording": "结束录制",
  "Save failed": "无法保存草稿",
  "Finish recording first": "请先结束录制",
  "Choose a MIDI or .kotone file": "请打开 MIDI 或 .kotone 文件",
  "B must follow A": "B 点必须晚于 A 点",
  "Local file": "本地文件",
  "Enter fullscreen": "进入全屏",
  "Play / pause": "播放或暂停",
  "Move / resize": "移动或调整长度",
  "Drag note / edge": "拖动音符或右侧边缘",
  "Draw / erase": "写入或删除",
  "Click / right-click": "左键或右键",
  "Box select": "框选",
  "Ctrl + drag": "Ctrl + 拖动",
  Duplicate: "复制",
  "Shift + drag": "Shift + 拖动",
  "Scroll / zoom": "滚动或缩放",
  "Wheel / Ctrl + wheel": "滚轮或 Ctrl + 滚轮",
  "Adjust knobs": "调整旋钮",
  "Drag / double-click to reset": "拖动或双击复位",
  "Play notes": "弹奏音符",
  "No notes yet": "还没有音符",
  "End of piece": "演奏结束",
  "Local MIDI": "本地 MIDI",
  "Open in a browser with WebGL 2": "请用支持 WebGL 2 的浏览器打开",
  Coupling: "耦合",
  "Hammer hardness": "琴槌硬度",
  "String stiffness": "琴弦刚度",
  Unison: "同音弦",
  Soundboard: "音板",
  "Damper pedal": "延音踏板",
  Width: "宽度",
  "Damper time": "制音时间",
  "Touch curve": "触键曲线",
  Output: "输出",
  "Hammer & case": "琴槌与琴体",
  "Pedal catch": "接踏",
  "Hammer travel": "击弦行程",
  "Sympathetic strings": "交感共鸣",
  "Una corda": "弱音踏板",
  "Half-pedal range": "半踏板范围",
  "String decay": "琴弦衰减",
  "Unison spread": "同音弦展宽",
  Room: "空间",
  "Stereo width": "立体声宽度",
  Level: "音量",
  Action: "击弦机",
  "Key travel": "琴键行程",
  Sympathetic: "交感共鸣",
  "Half pedal": "半踏板",
  "Body modes": "琴体模态",
  "Duplex & coupling": "泛音弦与耦合",
  "Bass projection": "低音投射",
  "Room decay": "空间衰减",
  "Key & pedal return": "琴键与踏板回位",
  "Upper projection": "高音投射",
  "Hammer impact": "击弦冲击",
  "String body": "弦列厚度",
  "Case response": "琴体响应",
  "Early reflections": "早期反射",
  "Felt recovery": "毛毡回弹",
  "Bow pressure": "弓压",
  "Near bridge": "近琴桥",
  Vibrato: "揉弦",
  Rosin: "松香",
  Release: "释音",
  Legato: "连奏",
  Body: "琴体",
  Brightness: "明亮度",
  "FM Index": "调制指数",
  Decay: "衰减",
  "Audio unavailable": "音频不可用",
};

export const $ = (id) => document.getElementById(id);
export const all = (selector) => [...document.querySelectorAll(selector)];
export const click = (id, fn) => ($(id).onclick = fn);
export const active = (node, value) => {
  node.classList.toggle("active", value);
  node.setAttribute("aria-pressed", String(!!value));
};

export function get(key, fallback) {
  try {
    return JSON.parse(localStorage.getItem("kotone:" + key)) ?? fallback;
  } catch {
    return fallback;
  }
}

export function put(key, value) {
  try {
    localStorage.setItem("kotone:" + key, JSON.stringify(value));
  } catch {
    toast(tr("Save failed"));
  }
}

const savedSettings = get("settings", {});
// Older builds saved their default even when the visitor never touched the fader.
if (!savedSettings.volumeSet && [0.4, 0.44, 0.78].includes(savedSettings.volume)) delete savedSettings.volume;

export const prefs = {
  language: "en",
  quality: "auto",
  reduce: matchMedia("(prefers-reduced-motion: reduce)").matches,
  camera: "cinema",
  color: "#486dff",
  volume: Number($("volume").defaultValue),
  muted: false,
  stable: false,
  ...savedSettings,
};
export const tr = (key) => (prefs.language === "zh" ? (zh[key] ?? key) : key);

export function icon(el, name, title) {
  el.querySelector("svg")?.remove();
  el.prepend(createElement(icons[name], { "aria-hidden": "true" }));
  if (title) {
    el.dataset.tip = title;
    el.title = tr(title);
    el.setAttribute("aria-label", tr(title));
  }
}

export function element(tag, text, parent) {
  const el = document.createElement(tag);
  if (text != null) el.textContent = text;
  parent?.append(el);
  return el;
}

export function button(parent, text, fn, description) {
  const b = element("button", null, parent);
  const span = element("span", text, b);
  if (description) element("small", description, span);
  b.onclick = fn;
  return b;
}

export function options(el, items, value) {
  el.replaceChildren(...items.map(([id, label]) => new Option(label, id)));
  el.value = value;
}

export function translate() {
  document.documentElement.lang = prefs.language === "zh" ? "zh-CN" : "en";
  for (const el of all("[data-i]")) el.textContent = tr(el.dataset.i);
  for (const el of all("[data-tip]")) {
    el.title = tr(el.dataset.tip);
    el.setAttribute("aria-label", el.title);
  }
  for (const el of all("[data-icon]")) icon(el, el.dataset.icon);
  $("shortcuts").replaceChildren();
  for (const [what, how] of [
    ["Play / pause", "Space"],
    ["Fullscreen", "F"],
    ["Play notes", "A W S E D F T G Y H U J K"],
    ["Draw / erase", "Click / right-click"],
    ["Move / resize", "Drag note / edge"],
    ["Box select", "Ctrl + drag"],
    ["Duplicate", "Shift + drag"],
    ["Scroll / zoom", "Wheel / Ctrl + wheel"],
    ["Adjust knobs", "Drag / double-click to reset"],
  ]) {
    const row = element("div", null, $("shortcuts"));
    row.className = "setting";
    element("span", tr(what), row);
    element("small", tr(how), row);
  }
}

let timer;
export function toast(message, ms = 3200) {
  clearTimeout(timer);
  $("message").textContent = message;
  $("message").hidden = !message;
  timer = setTimeout(() => ($("message").hidden = true), ms);
}
export function error(e) {
  toast(e?.message || String(e), 5200);
}
export function range(el, value = el.value) {
  el.value = value;
  el.style.setProperty("--fill", (100 * (el.value - el.min)) / (el.max - el.min) + "%");
}
