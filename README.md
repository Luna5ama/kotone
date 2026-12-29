# Kotone

Kotone 让同一件合成乐器在 Windows VST3 和浏览器里演奏。一个 `.kotone` 文件包含算法、控件和预设。格式 2 的每种合成结构都带有 WebAssembly，也能附带不同平台的 LLVM Bitcode。

- **在 DAW 中演奏**　[Windows x64 插件](docs/preview.md) 采用 Fluent UI 面板，点「音色库」按分类浏览、搜索并切换随附音色，也可拖入 `.kotone`。在[共用面板](docs/preview.md#共用序列调制和效果)编辑琶音、滑奏和调制，拖动重排六种效果。插件优先使用本机 Bitcode。没有匹配模块或 LLVM 不可用时，插件用内置的 Wasmtime 演奏。详见[后端选择与旧工程兼容](docs/runtime.md)。
- **在浏览器中试听**　[网页版播放器](docs/web.md) 默认用 F308 演奏约 1 分 47 秒的《钟》短版，曲库中可选完整版。支持 3D 悬浮键盘、钢琴卷帘、Web MIDI 录制、本地文件和 MIDI 导出。音频由本机的 Wasm 与 AudioWorklet 实时合成，也可以单独使用[合成引擎](docs/web.md#接入现有页面)。
- **设计乐器**　[工具链与 ABI](docs/build.md) 说明如何编译 C++ 或 Rust、打包多个目标、导出预设和验证音频。[设计说明](docs/design.md) 记录自动化、文件跟随和工程快照的约定。

只打开可信乐器。本机代码在 DAW 进程中执行，Wasm 也没有计算时间上限。

## 一键打包 Windows 插件与全部乐器

双击 [Build-Kotone.cmd](Build-Kotone.cmd) 或运行 `python tools/release.py`。产物是 `build/Kotone-v<版本号>-Win64.zip`，包含 VST3、LLVM-C.dll、合并的许可与署名、`Instruments/` 下的全部音色。使用 `python tools/release.py --list` 查看自动发现的入口。新增乐器遵循 [instruments/AGENTS.md](instruments/AGENTS.md)，无需修改发行脚本。首次配置与本机校准数据见[完整包构建](docs/build.md#完整包构建)。

## 从源码生成乐器

准备 Python 3.12+、Node.js、带 wasm-ld 的 Clang 22 和 Rust，详见[依赖与构建](docs/build.md)。从仓库根目录执行以下命令。

```sh
rustup target add wasm32-unknown-unknown
python tools/pack.py
python -m pip install numpy
python tools/fit_piano.py
```

输出位于 `build/dist/`。仅为网页打包时可在两条 Python 构建命令后加 `--wasm-only`。

| 乐器 | 源码 | 内容 |
| --- | --- | --- |
| Glass | [synth/glass.cpp](instruments/synth/glass.cpp) | 三个 FM 预设，共用两种算子结构 |
| 木鸣 Timber | [pluck/reed.rs](instruments/pluck/reed.rs) | Rust 拨弦模型，十二条波导耦合到共鸣板 |
| Piano | [piano/piano.cpp](instruments/piano/piano.cpp) | 由解析参数生成的示范钢琴，可选用录音重新拟合 |
| F308 Model | [piano/f308.cpp](instruments/piano/f308.cpp) | 独立的 96 声部物理模型，使用[本地校准数据单独构建](docs/f308.md) |
| Luce II | [violin/arco.cpp](instruments/violin/arco.cpp) | 复音弓弦小提琴，支持连奏、揉弦和踏板 |
| Lume Reed | [pluck/lumereed](instruments/pluck/lumereed/) | 萤簧，槌击簧片与非线性拾音 |
| Lume Grove | [synth/lumegrove](instruments/synth/lumegrove/) | 绒林，持续弦列与合成泛音 |
| Ebon | [synth/ebon](instruments/synth/ebon/) | 沉键，钢琴质感的饱满 midbass |
| Scatter | [synth/scatter](instruments/synth/scatter/) | 碎步，左右交替的超级锯齿爬音 |
| D-274 | [piano/d274](instruments/piano/d274/) | Resonance 三角钢琴，需要本地模型参数 |
| 跳珠 Ricochet | [pluck/ricochet](instruments/pluck/ricochet/) | Wasm 与 Windows x64 拨弦主奏 |
| 锋芒 Edge | [synth/edge](instruments/synth/edge/) | Wasm 与 Windows x64 合成主奏 |

[网页音色清单](docs/web.md#网页音色清单)列出新增的 13 件乐器、各自的预设数，以及 Aurora 分件和旧版主奏的支持情况。[出厂响度](docs/build.md#出厂响度)介绍如何准备供 VST3 和网页共用的乐器包。

仓库只收录乐器源码和构建工具。商业采样、私人录音、F308 校准产物及本机插件不随源码分发。

## 项目目录

`instruments/` 按类别存放乐器，`src/` 包含插件与浏览器引擎，`tools/` 用于编译和校准，`tests/` 包含打包、浏览器与宿主验证。`docs/` 提供接入和构建说明，`.vela/` 保存项目配置。

[GNU GPL v3](LICENSE) · 七首完整 MIDI 由 [Bernd Krueger](http://www.piano-midi.de/) 制作，连同 Kotone 剪辑的《钟》短版按 [CC BY-SA 3.0 DE](https://creativecommons.org/licenses/by-sa/3.0/de/) 提供。[曲目与来源](src/web/midi/CREDITS.txt)
