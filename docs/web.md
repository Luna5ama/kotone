# 网页播放器和合成引擎

[在线演奏](https://kotone.luna5ama.dev/)

## 从发布包构建 GitHub Pages 站点

运行 `npm --prefix src/web ci` 后，在仓库根目录执行 `python tools/web_dist.py --release <发行包路径> --out build/pages`。输出目录须为空。构建保留 Wasm 和预设，去掉原生模块。缺少内置乐器、包名重复或发现未登记的 Wasm 乐器时，构建会报错。请在 [EXTRAS](../tools/web_dist.py) 末尾追加新乐器，保留已有分享链接的编号。

将输出目录的内容发布到 `gh-pages` 分支根目录，保留空文件 `.nojekyll` 和仅含 `kotone.luna5ama.dev` 的 `CNAME`。GitHub Pages 从该分支发布。

## 网页音色清单

2026-12-28 核对的 `Kotone-Renames-Win64.zip` 有 52 件乐器，其中 50 件带 Wasm。网站保留原有 8 件（33 个预设），新增以下 13 件（60 个预设），共 21 件、93 个预设。括号内为各乐器的预设数。

| 用途 | 本次新增 |
| --- | --- |
| 主奏 | 极光 Aurora（13）、棱光 Prism（1）、卷云 Cirrus（1）、燧火 Flint（1） |
| 爬音 | 碎步 Scatter（8） |
| 贝斯 | 合金 Alloy（6）、沉键 Ebon（7）、涡流 Flux（2）、深潜 Trench（2） |
| 铺底 | 星环 Halo（2） |
| 管弦重击 | 齐奏 Tutti（5） |
| 人声 | 浮声 Aeria（5）、呼声 Holler（7） |

Aurora 主乐器保留全部预设。另有 29 个供独立编曲和路由的 [Aurora 分件](../instruments/synth/aurora/parts/)，均含 Wasm，可作为本地文件打开，未列入网站菜单。

### 2026-12-28 主奏迁移

上述归档包中的锋芒 Edge（3）和跳珠 Ricochet（7）为[格式 1](runtime.md)，仅含 Windows x64 LLVM Bitcode。从当前源码重建后，两件乐器均为格式 2，整库 52 件均含 Wasm。网站菜单仍保留 21 件。可拖入新版 Edge 和 Ricochet 的 `.kotone` 文件演奏。旧包和旧工程快照仍使用原生模块。

## 启动完整播放器

先按[源码构建](../README.md#从源码生成乐器)准备 Glass、Wire、Piano，并按 [F308 构建说明](f308.md) 生成默认乐器。这四个基础包放在 `build/dist/`，默认文件名为 `F308 Model.kotone`、`Piano.kotone`、`Glass.kotone` 和 `Wire.kotone`。F308 校准产物不随源码分发。

原有的另外四件乐器是 D-274 Resonance、Luce II、萤簧 Lume Reed 和绒林 Lume Grove。用[乐器打包工具](build.md#出厂响度)把它们放进 `build/dist/`，文件名依次为 `D274.kotone`、`Luce-Violin.kotone`、`LumeReed.kotone` 和 `LumeGrove.kotone`。网页构建时也会加入目录里已有的上述新增乐器。缺少某件时保留它的链接编号。打开指向缺失乐器的链接会回到 F308。

从仓库根目录执行以下命令。使用 Node.js 22 或更高版本和 Python 3.12 或更高版本。

```sh
npm --prefix src/web ci
npm --prefix src/web run build
python -m http.server 8360 --bind 127.0.0.1 --directory build/web
```

打开 [Kotone](http://127.0.0.1:8360/) 后，乐器和曲目加载完成就会尝试自动播放。若浏览器限制有声自动播放，默认电影镜头会在星空中缓慢移动，乐谱停在起点或分享位置。轻触画面空白处、点击播放按钮或按空格即可开始。已有打包站点时只需用静态服务器提供解压后的目录。部署时保留全部相对路径，通过 HTTPS 提供文件并为 JS 模块设置正确的 MIME 类型。网站没有外部运行时依赖或远程合成服务。本地乐器和 MIDI 留在浏览器里。

## 试听和编辑

- **演奏**　默认用 F308 Concert 演奏约 1 分 47 秒的李斯特《钟》短版，曲库第二项保留完整版。时间对应三维空间中的纵深，琴键和相机沿乐谱前进。播放时鼠标静止片刻，控件自动淡出，屏幕底边保留一条纯色进度线。在画面任意位置移动鼠标或轻触即可恢复控件。点相机可选机位，拖动空白处旋转、滚轮缩放。设置中可切换中英文、画质、颜色和减少动态效果。所有三维画质档都使用 FXAA 抗锯齿。长按琴键和 MIDI 长音会持续释放粒子，松键后逐渐消散。开启减少动态效果后，会固定机位并关闭琴键粒子。三维视图需要 WebGL 2，无 WebGL 2 时改用卷帘。
- **乐器**　点击右上角乐器名选择内置乐器、预设或本地 `.kotone`。上下拖动旋钮，Shift 微调，双击复位，也可直接输入数值。A/B 分别保留两组参数。播放中切换乐器会保持位置并重新触发还在按住的键。
- **曲库**　点击 Library 可换曲、新建、导入、导出、恢复最近一次编辑草稿。也可直接拖放 MIDI 或乐器。未修改的内置曲目可复制试听链接，链接包含曲目、位置、内置乐器、预设和旋钮值。收件人需要能访问同一站点。音量、语言、画质和相机偏好保存在本机。请导出 MIDI 长期保存，浏览器本地草稿只有一份。
- **播放**　网页主音量默认 100%（0 dB）。悬停音量条可查看增益。手动调整会在本机保存，不改变乐器包。空格播放或暂停。点击或拖动底部的缩略乐谱可定位到对应时间。旁边显示小节、拍位、拍号和按当前倍速计算的 BPM（以四分音符为单位）。点击速度倍数调整到 0.25–2 倍。循环菜单可选单曲重复或曲库连播，也可分别在播放头处设 A 和 B。F 在普通浏览模式切换全屏。
- **钢琴卷帘**　横向按节拍显示和编辑。左键写入、拖动音符或右边缘、右键擦除、Ctrl 框选、Shift 拖动复制、Delete 删除。滚轮上下滚动，Shift 横滚，Ctrl 缩放时间，Alt 缩放音高。触控可用选择和平移工具。下方控制轨可改力度、CC64 延音、CC1 调制和弯音。Ctrl+Z / Ctrl+Y 撤销和重做，Ctrl+S 导出。支持有 PPQ 时基的 SMF 0 和 1，保留轨道、速度变化、拍号和版权等事件。试听时所有轨道由当前一件乐器发声。
- **实时输入**　点琴键或用 A W S E D F T G Y H U J K 等键弹奏，Z / X 移八度，Shift 延音。用右下键盘按钮进入实时演奏，可固定全键盘视角和调力度。键盘输入或录制期间 F 用于弹奏。连接外设时选择支持 Web MIDI 的浏览器，允许访问并选择端口。红色录制按钮可新录或叠录，再按一次结束。录制保留力度、通道和踏板等消息，按原时值写入，导出为 MIDI。
- **曲目来源**　七首完整 MIDI 来自 [Bernd Krueger 的 Classical Piano Midi Page](http://www.piano-midi.de/)，按 [CC BY-SA 3.0 DE](https://creativecommons.org/licenses/by-sa/3.0/de/) 提供。参见[原站说明](http://www.piano-midi.de/copy.htm)和[曲目清单](../src/web/midi/CREDITS.txt)。七份原件原样打包。另附的《钟》短版由 Kotone 从同一份 MIDI 的第 1–12 小节和第 96 小节至曲终拼接而成，缩短了尾部留白，沿用原许可。导出保留原版权事件，为曲库曲目写入来源与许可，并在有编辑时标明修改。用户自带 MIDI 不会套用曲库署名。

<a id="web-levels"></a>
## 播放器响度和限幅

网页播放器直接运行 Wasm，不经过桌面效果链。按[出厂单音条件](build.md#出厂响度)独立测量，用[网页增益表](../tools/web_levels.json)将主音量 100% 时的单音校准至 −20 LUFS-I（允许 ±2 LU）。表中已包含通道电平差。未知乐器保持原增益。独立引擎 `loadInstrument` 仍输出模型原声，由接入者控制后级处理。

播放器在主音量之后、分析仪之前用同一个增益控制左右声道。采样峰值上限 0 dBFS，前瞻 3 ms，保持 6 ms，指数释放时间常数 55 ms，不补偿响度。它不保证采样间真峰值。满音量时连续强奏可能触发较大衰减，见[默认音量复测](#volume-20261228)。定位和切换音色会清空前瞻缓冲。参数设计参考 [Pro‑L 2](https://www.fabfilter.com/help/pro-l/using/advancedsettings) 和 [Fruity Limiter](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Limiter.htm) 对前瞻、释放与失真的说明。

更新音色后在仓库根执行 `python tools/check_web_loudness.py <解压后的音色目录> --write`，然后重新构建网站。省略 `--write` 可复测主音量 100% 时通过限幅器的结果。用 `node --test tests/limiter.test.mjs` 检查延迟、增益恢复、立体声比例和跨块峰值。

<a id="volume-20261228"></a>
### 2026-12-28 默认音量复测

48 kHz 下保持踏板，间隔 380 ms 重复五次六音和弦，力度 108。限幅上限为 −1.2 dBFS 时，初试 78% 主音量，F308 Concert 和 D274 Studio 的最大衰减分别为 3.91 和 6.28 dB。改为 40% 后，分别为 0 和 0.48 dB。

最终按演奏需求将主音量默认值设为 100%，让推子默认保持单位增益，由总线限幅器将采样峰值控制在 0 dBFS 以内。同一测试中两台琴最大衰减分别为 4.87 和 7.24 dB，力度 100 的单音均未触发限幅。旧版自动保存的 40%、44% 和 78% 随默认值更新，手动设置过的音量保持不变。

## 仅使用引擎

将 [kotone.js](../src/web/kotone.js) 和 [processor.js](../src/web/processor.js) 放在同一静态目录，通过 HTTPS 或 localhost 加载。页面需要支持 ES 模块、WebAssembly、AudioWorklet 和乐器使用的 Wasm 特性（例如 SIMD128）。所有 DSP 在浏览器内执行，无需服务端渲染、音频文件或界面框架。浏览器只编译当前预设对应的 Wasm，忽略可选的 LLVM Bitcode。缺少 Wasm 时加载失败。

## 准备静态目录

从仓库根目录执行下列命令，将两个 JS 文件和指定乐器的纯 Wasm 包写入 `build/web/`。可继续追加其他文件名或指定 `--out`。原始双后端乐器可以直接使用，省略 BC 能降低下载量。

```sh
python tools/web_dist.py build/dist/Glass.kotone build/dist/Wire.kotone build/dist/Piano.kotone
```

## 接入现有页面

下面的 ES 模块示例假设站点根目录指向 build/web。在用户点击操作中调用 playGlass()，以便浏览器允许出声。保留返回的 context 和 synth 供后续演奏。

```js
import { loadInstrument } from "/kotone.js";

export async function playGlass() {
  const context = new AudioContext();
  try {
    await context.resume();
    const response = await fetch("/Glass.kotone");
    if (!response.ok) throw new Error("Cannot load Glass");
    const synth = await loadInstrument(context, await response.arrayBuffer(), "bell");
    synth.node.connect(context.destination);
    const start = context.currentTime + 0.05;
    synth.control("tone", 80, start);
    synth.note(69, 0.7, start);
    synth.note(69, 0, start + 0.5);
    return { context, synth };
  } catch (error) {
    await context.close();
    throw error;
  }
}
```

本地 File 可直接用 `await file.arrayBuffer()` 代替网络请求。只载入可信乐器。Wasm 模块不允许导入宿主函数，但本引擎没有为单个模块设置运算限额。

## 调用约定

- `await loadInstrument(context, source, presetId?)` 接受 ZIP 或旧 JSON 的 ArrayBuffer、Uint8Array，也兼容旧 JSON 文本和对象。省略预设 ID 时取 defaultPreset。需要预览元数据时，先用 `await readInstrument(source)`，再把返回的原对象传给 loadInstrument。ZIP 解压需要浏览器支持 `DecompressionStream("deflate-raw")`。返回 name、controls、presets、preset 和双声道 AudioWorkletNode（node），由调用方连接输出。
- `note(key, velocity, when?, live = false)` 使用 MIDI 键号 0–127 和力度 0–1。力度为 0 表示松键。可用 `control(id, value, when?)` 设置控件实际值，范围由 min 和 max 指定。
- 同一个键同时来自乐谱和实时输入时，实时输入传 `live = true`，两边都松开才结束该音。`reset()` 清除声音和预排事件并保留旋钮，适用于跳转。传入 `reset(when)` 时在指定采样点重置乐谱声音，保留实时按键与之后预排的事件，可用于循环。
- `sustain(value, when?)`、`modulation(value, when?)` 接受 0–1，`bend(value, when?)` 接受 −1 至 1，`tempo(bpm, when?)` 接受正数。具体响应取决于乐器。
- when 使用音频上下文的绝对秒数。省略时尽快执行，迟到的事件在下一个可用采样点执行。预排乐句时留出消息传递时间。同一采样点按发送顺序处理。使用 OfflineAudioContext 时，排完事件后先 `await synth.flush()`，再调用 `context.startRendering()`。
- 换预设时，用同一上下文和包创建新实例，成功后再断开旧实例。调用 `synth.dispose()` 会立即切断尾音并释放节点。所有实例用完后调用 `await context.close()`。运行期错误可监听 node 的 processorerror 事件。

## 浏览器回归测试

完整播放器构建后，运行 `npm --prefix src/web test`。它使用 Node.js 验证七首完整曲目和《钟》短版的导入、时间映射和导出，以及各档画质的长音粒子和松键消散行为，再用 Python Playwright 在临时回环地址加载真实构建。浏览器测试使用本机 Chrome，静音前读取音频，模拟外部 MIDI 输入端口，并检查播放、控件唤醒、底边进度、画质切换、换乐器、触摸、编辑、录制、导出和恢复。截图和失败时的页面保存在 `build/player-test/`。

单独测试引擎时，安装 Python Playwright 和本机 Chrome，先构建乐器包。从仓库根目录运行下列命令。也可以附加 `--channel msedge`。

```powershell
python -m pip install playwright
python tests/web.py
python tests/web.py build/dist/Wire.kotone
python tests/web.py build/dist/Piano.kotone
python tests/web.py "build/dist/F308 Model.kotone"
```

测试仅在回环地址提供页面、模块和指定的包。实时测试在静音前读取波形，离线测试检查双声道有效信号和起音位置。Glass 额外验证跨结构预设、采样点参数变更与松键。可用 `--serve` 手动在浏览器里打开输出的地址，只跑离线测试，完成后用 Ctrl+C 退出。
