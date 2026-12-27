// Panel strings. English keys double as the fallback language.
const zh = {
  "Output spectrum": "输出频谱",
  "Stereo output": "立体声输出",
  "EQ response and output spectrum": "均衡响应与输出频谱",
  "Tap delay": "声部延迟",
  "Stereo echoes": "左右回声",
  "Decay envelope": "衰减包络",
  "Pre-delay": "预延迟",
  "Damping": "阻尼",
  "Sample and hold": "采样保持",
  "Transfer curve": "失真曲线",
  "Pre-filter": "前置滤波",
  "Add modulation": "添加调制",
  "Reset to default": "恢复默认值",
  Category: "分类",
  Library: "音色库",
  "Search instruments": "搜索音色",
  "All": "全部",
  Pianos: "钢琴", Strings: "弦乐", Orchestral: "管弦乐", Plucks: "拨弦",
  Leads: "主奏", Bass: "贝斯", Vocals: "人声", Pads: "铺底",
  Bells: "钟铃", Arps: "琶音", Other: "其他",
  "{0} presets": "{0} 个预设",
  "No matching instruments": "没有匹配的音色",
  "Install the Instruments folder next to Kotone.vst3.": "请将 Instruments 文件夹放到 Kotone.vst3 旁边。",
  Close: "关闭",
  Open: "打开",
  Export: "导出",
  More: "更多",
  Theme: "主题",
  "Use system setting": "跟随系统",
  Light: "浅色",
  Dark: "深色",
  "Built-in sound. Drop a .kotone file here to replace it.": "内置音色，把 .kotone 文件拖进来即可更换",
  "Following {0}": "正在跟随 {0}",
  "Sound saved in this project": "工程内保存的音色",
  Preset: "预设",
  "Previous preset": "上一个预设",
  "Next preset": "下一个预设",
  "Restore preset values": "恢复预设值",
  "Restore preset value": "恢复预设值",
  "Change parameter slot": "更换参数槽",
  "Change parameter slot…": "更换参数槽…",
  Local: "本地",
  "Not exposed to the DAW": "未接入 DAW 参数",
  "DAW parameter {0}. Select to change.": "DAW 参数 {0}，点击更换",
  Slot: "参数槽",
  Free: "空闲",
  "Kept for another instrument": "留给其他音色",
  "Existing automation stays on its slot and will control whatever is assigned there.":
    "已有的自动化包络会留在原来的槽上，改为控制新绑定到那里的旋钮。",
  "{0} will move to {1}.": "“{0}”会换到 {1}。",
  "This slot is kept for another instrument. Its binding will move to {0}.":
    "这个槽留给了其他音色，它的绑定会换到 {0}。",
  "This slot is kept for another instrument. Its binding will be replaced.":
    "这个槽留给了其他音色，原有绑定会被替换。",
  "{0} will become a local control.": "“{0}”会变成本地控件。",
  Change: "更换",
  Cancel: "取消",
  Dismiss: "关闭",
  "Drop to load this sound": "松开以加载音色",
  "Loading {0}": "正在加载 {0}",
  "Exported {0}": "已导出 {0}",
  "Couldn't load {0}": "无法加载 {0}",
  "Couldn't export {0}": "无法导出 {0}",
  "The previous sound is still playing.": "当前音色保持不变。",
  "Only .kotone files can be loaded.": "只能加载 .kotone 文件。",
  "The file can't be read. Check that it still exists and isn't in use.":
    "读不到这个文件，请确认它还在原处，且没有被其他程序占用。",
  "The file is damaged or isn't a Kotone instrument.": "文件已损坏，或者不是 Kotone 音色。",
  "The file now contains a different instrument. Open it again to switch.":
    "文件内容已换成另一件乐器，重新打开才会切换。",
  "This older instrument needs LLVM-C.dll next to Kotone.vst3.":
    "这件旧格式音色需要把 LLVM-C.dll 放在 Kotone.vst3 旁边。",
  "The file couldn't be written.": "文件写入失败。",
  "That change couldn't be made.": "这项更改没有生效。",
};

const chinese = navigator.language.toLowerCase().startsWith("zh");
document.documentElement.lang = chinese ? "zh-CN" : "en";

export function t(key, ...args) {
  const text = (chinese && zh[key]) || key;
  return text.replace(/\{(\d)\}/g, (_, i) => args[i]);
}
