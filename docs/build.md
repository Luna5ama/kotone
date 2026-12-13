# 构建与编写乐器

## 声音设计工具链

从仓库根目录执行。准备 Python 3.12+、Node.js 22+、Clang 22.1.8（含 wasm-ld）和支持 2024 edition 的 Rust。首次编译 C++ 会下载并校验 WASI SDK 35 sysroot，也可设置 WASI_SYSROOT 指向已有的 sysroot。Node.js 用于打包时验证模块，无需 npm 依赖。

```sh
rustup target add wasm32-unknown-unknown
python tools/pack.py
python -m pip install numpy
python tools/fit_piano.py
python tests/pack.py
```

打包器构建 [Glass](../instruments/synth/glass.cpp) 和 [Wood & Wire](../instruments/pluck/reed.rs)，同时生成插件内置的 Glass 头文件。第二个构建器生成 [Piano](../instruments/piano/piano.cpp)。[F308](f308.md) 需要独立的本地数据。已有校准头文件时可运行 `python tools/build_f308.py --reuse-header --out 目录`，目录内须有 F308Modes.h。三个构建器都接受 `--wasm-only`。默认在 Windows 生成 Wasm 和 x64 MSVC Bitcode，在其他系统生成 Wasm。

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
