# 构建与编写乐器

## 声音设计工具链

从仓库根目录执行。准备 Python 3.12+、Node.js 22+、Clang 22.1.8（含 wasm-ld）和支持 2024 edition 的 Rust。首次编译 C++ 会下载并校验 WASI SDK 35 sysroot，也可设置 WASI_SYSROOT 指向已有的 sysroot。Node.js 用于打包时验证模块，无需 npm 依赖。只有[插件面板](#插件面板)会用 npm 安装依赖。

```sh
rustup target add wasm32-unknown-unknown
python tools/pack.py
python -m pip install numpy
python tools/fit_piano.py
python tests/pack.py
```

打包器构建 [Glass](../instruments/synth/glass.cpp) 和 [木鸣 Timber](../instruments/pluck/reed.rs)，同时生成插件内置的 Glass 头文件。第二个构建器生成 [Piano](../instruments/piano/piano.cpp)。[F308](f308.md) 需要独立的本地数据。已有校准头文件时可运行 `python tools/build_f308.py --reuse-header --out 目录`，目录内须有 F308Modes.h。三个构建器都接受 `--wasm-only`。默认在 Windows 生成 Wasm 和 x64 MSVC Bitcode，在其他系统生成 Wasm。

## Windows x64 插件

准备一个 SDK 目录，放入以下 Git 检出，包含所需子模块。工具链版本是实测组合。

| 子目录 | 上游 | 实测版本 |
| --- | --- | --- |
| clap | [free-audio/clap](https://github.com/free-audio/clap) | e0657772aac32bb40ab383d9bc2e342ee77aab6a |
| wrapper | [free-audio/clap-wrapper](https://github.com/free-audio/clap-wrapper) | c3a2531a5e66572b4246fc64271e2103d0de37bb |
| vst3 | [steinbergmedia/vst3sdk](https://github.com/steinbergmedia/vst3sdk) | 3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96 |

CMake 下载带摘要校验的 nlohmann/json 3.12.0。先运行打包器生成内置乐器头文件。下面假设 KOTONE_SDKS 指向 SDK 目录，clang 在 PATH 上。

```powershell
python tools/pack.py
cmake -S . -B build/host -A x64 "-DSDKS=$env:KOTONE_SDKS"
cmake --build build/host --config Release --target Kotone_vst3 check
$llvm = Join-Path (Split-Path (Get-Command clang).Source) LLVM-C.dll
Copy-Item $llvm build/host/Release
Copy-Item $llvm build/dist
Copy-Item build/host/Release/Kotone.vst3 build/dist
Push-Location build/dist
../host/Release/check.exe
Pop-Location
python -m pip install numpy pedalboard mido
python tests/listen.py
python tests/accept.py
```

试听测试还需要 FFmpeg。将插件与乐器复制到没有 LLVM-C.dll 的独立目录可复验纯 Wasm 路径。详见[运行时及依赖声明](runtime.md)和[浏览器测试](web.md)。

## 插件面板

面板源码在 [src/editor](../src/editor/)，用微软的 [Fluent UI React v9](https://react.fluentui.dev/) 组件编写。CMake 构建插件时在该目录执行 `npm ci`，再用 esbuild 打成单个 HTML，作为资源嵌入 `Kotone.vst3`。首次构建需要联网。WebView2 SDK 同样由 CMake 下载并校验，加载器静态链接，无需随包附带 DLL。

[Editor.h](../src/Editor.h) 负责窗口、WebView2 和对话框，与页面只交换 JSON。文件路径由宿主从拖入的 File 对象读取。页面不联网。WebView2 的数据目录是 `%LOCALAPPDATA%\Kotone`。

拖放由 WebView2 自己注册的 OLE 目标接收。FL Studio 等宿主的插件窗口也注册了目标，OLE 选最内层的一个，因此只设置 `DragAcceptFiles` 的子窗口收不到文件。

```powershell
python -m pip install playwright
python tests/editor.py --shots build/editor-shots
```

测试用 `check.exe` 在单独的隐藏桌面上打开真实面板，约十几秒，不占用鼠标、焦点或你的 WebView2 数据。它需要 `build/dist` 中的 Glass 和 Wire，会模拟带拖放目标的宿主窗口执行一次完整的 OLE 拖放。`check.exe --panel 文件.kotone` 可以在当前桌面单独打开面板。

### 面板打开速度

首次打开先用原生窗口显示当前音色名和预设，WebView2 在宿主返回消息循环后启动。完整控件仍需等待浏览器和 React 就绪。没有打开过编辑器的实例不启动 WebView2。

关闭编辑器时，已就绪的页面转入隐藏窗口，停止参数轮询和文件跟随。每个界面线程最多暂存最近两个页面，便于在两条轨道间来回切换。页面只供原实例使用，闲置两分钟、被更新的页面挤出或插件销毁时释放。重开时重新读取音色、主题和所有控件值，丢弃旧窗口尚未处理的消息。详见[面板复用验证](#面板复用验证)。

在仓库根目录运行下列命令。计时使用独立的 WebView2 数据目录。第一条数据是首次打开，后五条每次销毁编辑器、等待约 700 毫秒，再打开同一实例。计时前交替把首个滑杆置于两端，避免把旧画面当作新一帧。可在 `--timing` 后传入带滑杆的乐器路径。

```powershell
$env:WEBVIEW2_USER_DATA_FOLDER = Join-Path $PWD 'build/panel-test-profile'
./build/host/Release/check.exe --hidden --timing
./build/host/Release/check.exe --hidden --lifecycle
```

`show_ms` 记录宿主创建、挂接和显示窗口的累计耗时。`paint_ms` 包含一次原生窗口绘制。`frame_ms` 要等首个滑杆有布局且数值正确，再等两次 `requestAnimationFrame` 回调。它包含测试消息往返时间。不同宿主、机器负载和刷新率会影响结果。

#### 面板复用验证

2026-12-25 · 0.3.0 工作区，基于 `d3ee3c4` 的 Windows x64 Release。原来每次关窗都关闭 WebView2 控制器，本机内置 Glass FM 重开通常需约 0.6–0.7 秒。保留单个页面无法兼顾两条轨道交替打开，改用上述两个独立页面。曾尝试让浏览器完全隐藏直到 React 挂载，首次控件就绪反而更慢，最终让浏览器在原生首屏上透明加载。

在隐藏桌面用 D-274 交替测试新旧构建，各重开 10 次，`frame_ms` 中位数从 763 毫秒降至 21 毫秒。另用独立 VST3 宿主从安装目录连续重开 Glass FM 16 次，交替先销毁宿主父窗口和先释放编辑器，等待两次动画帧回调的中位数为 19.6 毫秒。实测两分钟后释放，重开能还原参数。这些计时仅代表本机同一实例的热重开。首次启动仍受 WebView2 启动速度影响，系统繁忙时有超过 10 秒的超时样本。

## 打包格式 2

将[清单](example.instrument.json)与每个结构对应的文件放在同一目录。以下示例有两个结构，pair 额外提供两个平台的代码。

```text
manifest.json
pair.wasm
pair.x86_64-pc-windows-msvc.bc
pair.aarch64-apple-darwin.bc
twin.wasm
```

执行 `python tools/pack.py manifest.json Example.kotone`。可加 `--wasm-only` 排除全部 BC。各平台需要分别编译，文件名中的目标必须符合模块实际目标。为新增的 C++ 乐器复用编译流程时，可参照 [Piano 构建器](../tools/instruments.py) 的 cpp_module 和 pack 调用。

产物是 UTF-8 JSON。打包器按结构 ID 写入 `modules[id].wasm` 和 `modules[id].bitcode[triple]`，值为小写十六进制字符串。没有 BC 的结构使用空对象。每个结构必须有 Wasm。打包器用 Node 校验二进制、导入与导出名，不执行算法。自定义模块仍需实测入口签名、内存和音频。每个预设指定结构和控件实际值，defaultPreset 为默认预设 ID。

## DSP ABI 1

每个模块导出以下 C 入口。Wasm 必须无导入，同时导出 memory 和 __heap_base。指针使用 wasm32 字节偏移。数学库静态链接到模块，不能依赖 WASI 服务。不能自行增长内存或使用宿主状态区作为堆。

```cpp
extern "C" void kotone_v1(void* state, float* left, float* right,
    unsigned frames, float sampleRate, const float* parameters,
    int key, float frequency, float value);
```

- 每实例独占 4 MiB、64 字节对齐的全零内存。每次激活、重置和换乐器后重新初始化。没有析构回调。模块需要保证布局和大小满足要求，不能保存宿主传入的音频或参数指针。
- frames 大于零时写满左右声道，key 为 -1。宿主按事件采样位置分段。零帧调用仅传递事件，不能读写音频缓冲。MIDI 键号的 value 大于零表示按下，零表示释放。frequency 为 Hz。-2 是调制轮，-3 是归一化弯音，-4 是 BPM，-5 是延音踏板。当前按键合并通道，未提供 MPE。
- parameters 是按 controls 数组排列的实际值。线性或对数映射，上限 128 个面板控件。slot 与数组位置独立。缺席的绑定休眠，槽位耗尽时新控件仍可本地调节。主动重绑写进工程。参数分段更新，滤波和平滑由乐器处理。
- 模块必须提供确定的 ABI 和有效代码。宿主可从 Windows UCRT 解析数学函数。外部依赖需在打包前闭合。仅在入口本身可重定向时设置 dsp.portableEntry。LLVM ORC 在装载时进行本机编译，进程内复用最近八个模块。未实现跨进程目标缓存。当前编译可能短暂阻塞加载界面。
- 只加载可信代码。清单检查不能保证二进制的正确性，错误的模块可能导致 DAW 退出。音频回调不应分配内存、阻塞或访问文件。

## 出厂响度

Glass、Piano 和 木鸣 Timber 在合成算法的立体声输出端使用固定增益。F308 和 Luce II 的构建器直接设置输出旋钮和预设。F308 中间模型拟合录音时使用 `--reference-level` 保留参考电平，最终模型再应用出厂电平。

已有成品时，按下面的方式导入。示例中的 `originals` 表示本地存放原始乐器的目录。可单独指定其中任一件。工具按包内的乐器标识识别型号，保留 Wasm 和各平台的 Bitcode，调整默认输出和各预设，保留预设间的增益差。重复执行同一配方不会叠加增益。

```powershell
python tools/factory.py "originals/F308 Model.kotone" "originals/D274 - Resonance.kotone" originals/Luce-II.kotone originals/LumeReed.kotone originals/LumeGrove.kotone
npm --prefix src/web run build
```

VST3 直接打开 `build/dist/` 下的乐器，网页使用同一份包裁去 Bitcode 的副本。已经保存的工程快照、试听链接中的自定义旋钮和播放器主音量继续生效。D-274 等乐器的资料来源和改动说明见[乐器署名](../instruments/CREDITS.txt)。

### 复测

按 [F308 验收说明](f308.md)构建测试宿主，准备 Kotone VST3、网页的 Node 依赖和带 ebur128 的 FFmpeg。运行以下命令测量乐器的原始立体声输出。

```powershell
$files = (Get-ChildItem -Path build/dist/*.kotone).FullName
python tests/loudness.py @files --jobs 4
```

测试宿主以 48 kHz、128 帧播放默认预设。校准只采用七首完整 MIDI，避免重复计算《钟》的短版。每首渲染后保留两秒尾音，分别测量综合响度和真峰值。七首等权，综合响度的算术平均目标约为 −28.5 LUFS。结果写入 `build/loudness.json`。校准只改变每件乐器的固定输出增益，单首曲子的响度会随音域、速度、音长和踏板而变化。
