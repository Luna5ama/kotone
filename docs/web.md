# 浏览器合成引擎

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
    const synth = await loadInstrument(context, await response.text(), "bell");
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

本地 File 可直接用 `await file.text()` 代替网络请求。只载入可信乐器。Wasm 模块不允许导入宿主函数，但本引擎没有为单个模块设置运算限额。

## 调用约定

- `await loadInstrument(context, source, presetId?)` 接受包的 JSON 文本或已解析对象，省略预设 ID 时取 defaultPreset。返回 name、controls、presets、preset 和双声道 AudioWorkletNode（node），由调用方连接输出。
- `note(key, velocity, when?)` 使用 MIDI 键号 0–127 和力度 0–1。力度为 0 表示松键。可用 `control(id, value, when?)` 设置控件实际值，范围由 min 和 max 指定。
- `sustain(value, when?)`、`modulation(value, when?)` 接受 0–1，`bend(value, when?)` 接受 −1 至 1，`tempo(bpm, when?)` 接受正数。具体响应取决于乐器。
- when 使用音频上下文的绝对秒数。省略时尽快执行，迟到的事件在下一个可用采样点执行。预排乐句时留出消息传递时间。同一采样点按发送顺序处理。使用 OfflineAudioContext 时，排完事件后先 `await synth.flush()`，再调用 `context.startRendering()`。
- 换预设时，用同一上下文和包创建新实例，成功后再断开旧实例。调用 `synth.dispose()` 会立即切断尾音并释放节点。所有实例用完后调用 `await context.close()`。运行期错误可监听 node 的 processorerror 事件。

## 浏览器回归测试

安装 Python Playwright 和本机 Chrome，先构建乐器包。从仓库根目录运行下列命令。也可以附加 `--channel msedge`。

```powershell
python -m pip install playwright
python tests/web.py
python tests/web.py build/dist/Wire.kotone
python tests/web.py build/dist/Piano.kotone
python tests/web.py "build/dist/F308 Model.kotone"
```

测试仅在回环地址提供页面、模块和指定的包。实时测试在静音前读取波形，离线测试检查双声道有效信号和起音位置。Glass 额外验证跨结构预设、采样点参数变更与松键。可用 `--serve` 手动在浏览器里打开输出的地址，只跑离线测试，完成后用 Ctrl+C 退出。
