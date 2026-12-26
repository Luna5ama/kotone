# Windows x64 宿主运行时

[构建与编写乐器](build.md) · [浏览器运行时](web.md)

将 `Kotone.vst3` 放入宿主的插件目录即可演奏格式 2 的乐器。若希望使用 Windows x64 原生优化，再将与构建工具链匹配的 `LLVM-C.dll` 放到插件文件旁，重新启动宿主。验证程序按自己的可执行文件所在目录查找 DLL。

## 加载规则

1. 从预设的 `structure` 找到对应的 `modules` 项。格式 2 必须提供 `wasm`，即使附带原生模块也不能省略。打包器验证 Wasm。VST 对 ZIP 包先检查目录和清单引用，仅在使用 Wasm 时解压并编译对应模块。
2. 如果 `bitcode` 中存在 `x86_64-pc-windows-msvc`，插件优先通过 LLVM ORC 编译。只识别当前平台，其他平台的条目留在包内。没有本机模块、缺少 LLVM DLL 或 LLVM 返回编译失败时，使用同一结构的 Wasm。
3. Wasm 由静态链接的 Wasmtime 48.0.11 通过 Cranelift 编译。无需另装 Wasmtime。模块不能有导入，必须导出 `memory`、`__heap_base` 和 ABI 1 的 `kotone_v1`。加载失败时，文件热重载保留原实例。
4. 工程快照沿用四字节长度前缀，ZIP 内用 `state.json` 保存预设索引、参数槽和数值，并保留清单和全部模块。恢复时在当前机器重新选择后端。旧 JSON 快照也可恢复。导出单预设会一起保留该结构的 Wasm 和全部平台 Bitcode。后端切换后浮点结果可能有细微差异。

旧格式 1 的乐器和工程快照仍走 LLVM，依赖原先的 DLL。旧包只含 Bitcode，单预设导出保留格式 1 的语义，使用 ZIP 容器。要在浏览器中演奏，需要从源码构建 Wasm 并重新打包。

## 内存与实时行为

每个 Wasm 实例有独立的 Store、线性内存和全局变量。同一结构切换预设时可复用已编译模块。宿主将 `__heap_base` 向上对齐至 64 字节，依次布置 4 MiB 零初始化状态区、左右声道各 4096 个 float 和 128 个 float 参数。加载时按需扩容，线性内存上限 64 MiB，之后禁止增长。乐器需把可重置状态放入宿主提供的状态区，不能用堆分配覆盖这些区域。

处理长缓冲时宿主分段调用，每段最多 4096 帧，只向第一段传递该次事件。零帧事件也会送入乐器。激活、重置和全部停音会清空状态区。若渲染过程中触发 Wasm trap，当前实例输出静音，直到重置或重新加载。

仅加载可信的乐器。原生模块有进程内代码执行权限，Wasm 也没有执行时限。加载时的回退无法处理原生代码运行中的崩溃或任一后端的无限循环。

## 构建依赖

ZIP 由静态链接的 miniz 3.1.0 处理，其许可随发布包分发。CMake 自动下载并校验 [Wasmtime Windows x64 C API](https://github.com/bytecodealliance/wasmtime/releases/tag/v48.0.11)。已解压完整 SDK 时，可在配置命令中传入 `-DWASMTIME_ROOT=<目录>`，其中应有 `include/wasmtime.h` 与 `lib/wasmtime.lib`。精简版 `min` 缺少编译器。分发构建产物时请附上 SDK 的 LICENSE 和所需第三方声明。
