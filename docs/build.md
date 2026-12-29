# 构建与编写乐器

## 完整包构建

版本号统一维护在 [Version.h](../src/Version.h)。发行包文件名、插件面板、宿主版本和 Windows 文件属性自动同步。插件文件名固定为 `Kotone.vst3`。

准备下文列出的声音设计工具、NumPy、Windows x64 SDK 与 Visual Studio C++ 工具链。双击仓库根目录的 [Build-Kotone.cmd](../Build-Kotone.cmd) 即可重建插件与整库。也可以从 PowerShell 7 运行。

```powershell
python tools/release.py --list
./Build-Kotone.cmd
```

输出为 `build/Kotone-v<版本号>-Win64.zip`。解压得到单层 `Kotone/`，只有 `Kotone.vst3`、`LLVM-C.dll`、`LICENSE.txt`、`Instruments/library.json` 和 `Instruments/<分类>/*.kotone`。分类由 `tools/release.py` 的 `CATEGORIES` 指定，未指定的音色放入 Other。脚本只打包本次构建的文件。每个入口独立输出，重名、重复乐器 ID、缺少参数或构建失败时保留旧 ZIP。脚本不改 DAW 安装。用 `--out 路径.zip` 可以另存。安装后重启正在使用旧插件的宿主。

脚本使用环境变量 `CMAKE` 和 `KOTONE_SDKS`、PATH 里的 CMake 或已有 `build/host/CMakeCache.txt`。也可在仓库根新建不进版本库的 `kotone.local.json`，填写本机路径。

```json
{"cmake":"C:/tools/cmake/bin/cmake.exe","sdks":"D:/audio-sdk"}
```

本地拟合参数和第三方模型头文件仅用于编译。迁移到新检出时保留以下输入，避免用不同模型的中间结果替代。缺失时编译会失败。它们都不单独进入发行包。

| 目录 | 本机输入 |
| --- | --- |
| `instruments/piano/.local/` | [F308 校准](f308.md)的单一近场表 `F308Direct.h` |
| `instruments/piano/d274/.local/` | D-274 Resonance 的 `D274Modes.h`、`BridgeRise.h`、`CaseModes.h`、`StrikeLevel.h`、`VoiceBalance.h` |
| `instruments/pluck/ricochet/.local/` | 对应 1.1 版的 `Voice.h` 和 `Profile.h` |

### 新检出复用已发行的模型

没有上述本机输入时，可从自己信任的完整 Kotone 发行包复用 F308、D274 和跳珠。跳珠须来自包含 Wasm 的格式 2 发行包。其余乐器和插件仍从当前源码构建。复用会保留原包中这三件乐器的声音、名称与预设，修改它们的源码后应使用本机输入重新编译。

```powershell
python tools/release.py --reuse-banks D:/releases/Kotone-Library-Win64.zip --out build/rebuilt.zip
```

脚本按文件名查找音色并校验乐器 ID，兼容平铺和分类目录。缺失、重名或 ID 不符时终止。只构建网页播放器可直接使用 [网页构建说明](web.md) 中的 `--release`，无需本机模型和 VST3 SDK。

### 新增音色

按[乐器目录约定](../instruments/AGENTS.md)放在 `instruments/<类型>/` 或其子目录。每件选一种入口。

- `build.py` 或 `build_*.py` 接收 `--out 目录`，把最终 `.kotone` 直接写到该目录。适合 Rust、定制表生成和多步骤建模。脚本从仓库根启动，按自身路径定位源码。
- `名称.instrument.json` 使用下文的乐器清单，去掉 `modules`。每个结构对应同级的 `<结构ID>.cpp`，额外头文件可放同级 `.local/`。格式 2 生成 Wasm 和原生 Bitcode，格式 1 仅用于兼容旧版原生乐器。
- 单独放入已完成的 `.kotone`，验证后收录，旧 JSON 包会转成 ZIP。只使用可信来源的构建脚本和乐器。

隐藏目录、`build/` 和 `__pycache__/` 不参加扫描。默认预设和音量属于各乐器自身的构建输入。`tools/factory.py` 仅保存已有乐器的特殊校准配方。新增乐器无需在这里登记。网页播放器的固定分享编号另行维护。

## 声音设计工具链

从仓库根目录执行。准备 Python 3.12+、Node.js 22+、Clang 22.1.8（含 wasm-ld）和支持 2024 edition 的 Rust。首次编译 C++ 会下载并校验 WASI SDK 35 sysroot，也可设置 WASI_SYSROOT 指向已有的 sysroot。Node.js 用于打包时验证模块，无需 npm 依赖。只有[插件面板](#插件面板)会用 npm 安装依赖。

```sh
rustup target add wasm32-unknown-unknown
python tools/pack.py
python -m pip install numpy
python tools/fit_piano.py
python tests/pack.py
```

打包器构建 [Glass](../instruments/synth/glass.cpp) 和 [木鸣 Timber](../instruments/pluck/reed.rs)，同时生成插件内置的 Glass 头文件。第二个构建器生成 [Piano](../instruments/piano/piano.cpp)。[F308](f308.md) 需要独立的本地数据。已有近场标定头文件时可运行 `python instruments/piano/build_concert.py --out build/f308-ready`。从输出目录已有的 `F308Direct.h` 单独打包可用 `python tools/build_f308.py --direct --reuse-header --out 目录`，可加 `--wasm-only`。单话筒拟合试验使用 `F308Modes.h`，省略 `--direct`。默认在 Windows 生成 Wasm 和 x64 MSVC Bitcode，在其他系统生成 Wasm。

## Windows x64 插件

准备一个 SDK 目录，放入以下 Git 检出，包含所需子模块。工具链版本是实测组合。

| 子目录 | 上游 | 实测版本 |
| --- | --- | --- |
| clap | [free-audio/clap](https://github.com/free-audio/clap) | e0657772aac32bb40ab383d9bc2e342ee77aab6a |
| wrapper | [free-audio/clap-wrapper](https://github.com/free-audio/clap-wrapper) | c3a2531a5e66572b4246fc64271e2103d0de37bb |
| vst3 | [steinbergmedia/vst3sdk](https://github.com/steinbergmedia/vst3sdk) | 3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96 |

这个版本的 clap-wrapper 声明支持宿主菜单，但弹出函数直接返回失败。[HostMenu.cmake](../cmake/HostMenu.cmake) 只在构建目录中生成适配后的源文件，使用 VST3 的 IComponentHandler3 创建参数菜单。升级 wrapper 时需核对上游实现。共用 SDK 目录保持原样。

CMake 下载带摘要校验的 nlohmann/json 3.12.0 和 miniz 3.1.0。先运行打包器生成内置乐器头文件。下面假设 KOTONE_SDKS 指向 SDK 目录，clang 在 PATH 上。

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

从 0.5.0 起，`.kotone` 是标准 ZIP32 文件，使用 Deflate，也可读取 Store 条目。根目录的 `manifest.json` 为 UTF-8，`containerVersion: 1` 只表示容器版本。`formatVersion` 仍区分原生乐器（1）和可移植乐器（2）。插件和工具仍能读取原有 JSON 文件。老版本插件不能读取 ZIP 音色或新存的工程快照。

格式 2 的 `modules[id].wasm` 和 `modules[id].bitcode[triple]` 是包内路径，例如 `modules/0/portable.wasm` 和 `modules/0/x86_64-pc-windows-msvc.bc`。格式 1 的 `modules[id]` 直接指向 `modules/0/native.bc`。各条目存原始字节。以清单中的路径为准，模块引用必须唯一。文件大小及解压后的总大小分别限制为 64 MiB，最多 4096 个条目。Python 脚本可使用 [read_bank 和 write_bank](../tools/bank.py) 读写两种乐器结构。

格式 2 中，没有 BC 的结构使用空对象。每个结构必须有 Wasm。打包器用 Node 校验二进制、导入与导出名，不执行算法。自定义模块仍需实测入口签名、内存和音频。每个预设指定结构和控件实际值，defaultPreset 为默认预设 ID。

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

## 挡位控件与爬音

控件加上 `steps` 就成为挡位滑杆。`min` 到 `max` 的每个整数对应一个标签，数量必须一致，曲线用 `linear`。DSP 收到四舍五入后的整数。面板显示刻度，DAW 自动化显示标签，网页显示为下拉框。旧版插件会忽略 `steps`，显示成普通滑杆。

```json
{"id":"rate","type":"steps","steps":["1/4","1/8","1/16"],"min":0,"max":2,"default":2}
```

[arp.h](../instruments/arp.h) 提供爬音的节拍、走向、音长、摇摆和左右交替，[tools/arp.py](../tools/arp.py) 生成七个挡位定义。新版乐器给预设写入 `rack.params`，由宿主处理琶音。见 [Scatter](../instruments/synth/scatter/) 和 [出厂转换](../tools/factory_rack.py)。仅在编译干声模块时运行该转换。旧控件保留在原 ABI 位置并标明 `retired`，不再显示或占用新工程的自动化槽。已编译的旧包仍保留原有处理，用 `--reuse-banks` 时应选择已迁移的发行包。`python tests/arp.py` 检查顺序、换挡、和弦切换、踏板和不同缓冲长度。

## 出厂响度

Kotone 新增或修改音色时，逐个校准出厂预设。用 velocity 100 的单音，经过 FL Studio 通道 −5.2 dB 衰减后，目标为 −20 LUFS-I，合格范围为 −22 到 −18 LUFS-I。普通音色用 MIDI 60，贝斯用 MIDI 36，按住 2 秒再收录 1 秒尾音。在 48 kHz 立体声下保留预设效果，除通道衰减外关闭外部处理。用固定增益校准，保留力度动态，复测响度和峰值。

桌面版在效果链之后统一应用预设固定增益 `outputGainDb`，没有效果的直通路径也用同一增益。旧快照缺省为 0 dB。发行脚本按乐器 ID 和预设 ID 从[校准表](../tools/factory_levels.json)写入绝对值，Aurora 分层使用[独立表](../instruments/synth/aurora/parts/levels.json)的 `solo` 列。新增预设先测量，再将原增益加上目标与实测的差值，重新打包并复测。短促音色可在合格范围内多留峰值余量。网页播放器按[独立路径校准](web.md#web-levels)。

安装 pedalboard、mido、numpy、scipy 和 pyloudnorm，解压发行包后运行以下检查。脚本记录插件浮点直出响度和采样峰值，另报模拟 FL 通道衰减后的响度、采样峰值和四倍重采样估计的真峰值。通道后响度偏差超过 2 LU 或采样峰值达到 0 dBFS 时返回失败。直出可以超出满刻度，导出到定点格式前需检查实际演奏的总线余量。参见[本次修订](#linear-output)。

```powershell
python tools/check_loudness.py Kotone/Kotone.vst3 Kotone/Instruments build/single-note.json
```

<a id="linear-output"></a>
### 2026-12-28 线性输出

此前全库按通道后 −18 LUFS-I 校准，效果链在绝对值 0.72 以上逐声道软削波。移除该处理后，旧快照里的 `rack.protect` 不再生效。F308 和 D274 也去掉了模型末端的饱和曲线，保留发声模型内部的非线性。单音校准覆盖 52 件乐器的 132 个预设。Flint Held 的通道后采样峰值为 −0.15 dBFS，估计真峰值为 +0.13 dBTP，实际混音需要额外余量。

### 2026-12-26 单音校准修订

0.6.1 以插件直出 −20 LUFS-I 为基准，FL 通道衰减后约为 −25.2 LUFS-I。0.6.2 改在通道衰减后验收，以直出约 −12.8 LUFS-I 为起点，按各预设的软限幅响应复测校正。

### 声源初始电平

Glass、Piano 和 木鸣 Timber 在立体声输出端使用固定增益。F308、Luce II、萤簧和绒林的构建器调用 `tools/factory.py`。F308 中间模型拟合录音时使用 `--reference-level` 保留参考电平，最终模型再应用出厂设置。D-274 和两款旧版主奏在完整包构建时从源码与本机参数重建，也能单独从已有成品导入。

示例中的 `originals` 指本地原始乐器目录。可单独指定其中任一件。导入器按 ID 识别乐器，保留已有模块。新版默认预设按 `STUDIO` 设置音色和固定输出。F308 的五个预设共享近场标定，包括 Classic。其他乐器的 Classic 保存上一版校准后的默认音色。重复导入不会叠加增益。Luce II、萤簧和绒林的 Dry 保留泛音并关闭共用合唱和空间。

```powershell
python tools/factory.py "originals/F308 Model.kotone" "originals/D274 - Resonance.kotone"
python instruments/violin/build_arco.py --out build/dist
python instruments/pluck/lumereed/build.py --out build/dist
python instruments/synth/lumegrove/build.py --out build/dist
npm --prefix src/web run build
# 导入会保留原包的格式。旧格式 1 需要从源码重建才能获得 Wasm。
python tools/factory.py "originals/Ricochet.kotone" "originals/Edge.kotone" --out build/dist
```

VST3 直接打开 `build/dist/` 下的乐器，网页使用同一份包裁去 Bitcode 的副本。已经保存的工程快照、试听链接中的自定义旋钮和播放器主音量继续生效。D-274 等乐器的资料来源和改动说明见[乐器署名](../instruments/CREDITS.txt)。

### 旧版整曲对照（2026-12-26 前）

按 [F308 验收说明](f308.md)构建测试宿主，准备 Kotone VST3、网页的 Node 依赖和带 ebur128 的 FFmpeg。运行以下命令测量乐器的原始立体声输出。

```powershell
$files = @(Get-ChildItem -Path build/dist/*.kotone).FullName
if (Test-Path build/vst-only) { $files += @(Get-ChildItem -Path build/vst-only/*.kotone).FullName }
python tests/factory_bank.py @files
python tests/loudness.py @files --jobs 4
```

测试宿主以 48 kHz、128 帧播放默认预设。旧版校准只采用七首完整 MIDI，避免重复计算《钟》的短版。每首渲染后保留两秒尾音，分别测量综合响度和真峰值。七首等权，原目标为平均 −28.5 LUFS。现行出厂验收改用单音，整曲仅供回归对照。结果写入 `build/loudness.json`。校准只改变每件乐器的固定输出增益，单首曲子的响度会随音域、速度、音长和踏板而变化。
