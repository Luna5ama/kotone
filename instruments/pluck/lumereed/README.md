# 萤簧 Lume Reed

一件 40 声部的原创 Kotone 键盘。试着把左手放在 G2 和 D3，右手依次按下 F♯3、B3、A4。让最后一个音多留一拍，缓慢推起调制轮，再松开踏板。短音是槌尖碰到簧片的声音，长音会逐渐亮起来。

## 演奏

在 Kotone 的 **Load** 里打开 `LumeReed.kotone`，或者把文件拖到插件面板。默认的「萤簧」适合分解和弦和带旋律的伴奏。「灯下」更贴近键面，「潮汐」适合留白较多的长和弦，「雨石」适合短音和切分。Classic 保留上一版默认音色，Insert • External FX 为已有外接效果的工程关闭内置合唱和小厅。

- 力度 30–55 留出轻巧的木质音头，65–85 适合旋律，95 以上能听清簧片的亮边。
- CC1 能在按住琴键时推亮泛音。CC64 支持半踏和换踏。弯音轮范围为上下两个半音。
- 前四个旋钮是萤光、槌尖、余振和浮动。萤光调合成层，浮动控制泛音和声像的起伏。槌尖控制接触硬度，余振改变簧片损耗，后两项在下次击键时生效。
- 翻页可调木腔、松键、小厅和音量。需要更干的声音，可把小厅调到零。在和声密集的段落，先收一点调制轮，内声部会更清楚。
- 泛音按每根簧片的相位补充第二至第四分音，经过槌击后逐渐显现。合唱只给中上频加缓慢移动的短延迟。两项可分别回零。

## 发声

`lumereed.cpp` 是完整实时算法。两个不同宽度的力脉冲模拟软槌压入和较短的表面接触。每个声部含十个有损振动模态，其中有一对略微错开的基频、短促的非整数倍分音和一个安装点横振近似。琴键和回落动作还激励共用的五个木腔模态。触键越重，接触越短，激起的高频越多。松键改变阻尼，踏板可中途接回尚未耗散的振动。

主模态的速度和位移驱动非线性拾音近似。它们的合成振幅经平滑后驱动两组微偏调的合成分音，随各自的慢相位改变奇偶次谐波的比例和声像。合成层有很短的独立收尾。琴身、音区平衡和拾音曲线靠试听手工设定。八路反馈延迟网络产生空间感，输出端有直流抑制和软限幅。音色中没有录音、采样攻击头、逐音残差或演奏数据。

构思音头时参考了 [Gabrielli 等关于电钢琴非谐分音的研究](https://pubmed.ncbi.nlm.nih.gov/33261386/)。它给了我把瞬态振动与拾音分开处理的思路。萤簧的频比、阻尼和合成层由原创演奏调出，不对应特定商品型号。

## 构建与试听

使用 Kotone 格式 2、DSP ABI 1。需要已有 Kotone 检出、Clang 22.1.8 和 wasm-ld、WASI SDK 35 sysroot、Node.js 22 或更新版、Python 3.12 或更新版。Windows x64 下同时生成 Wasm 和本机 LLVM Bitcode。仅编译便携模块可给 `build.py` 加 `--wasm-only`。

下面的 PowerShell 7 命令从**本文件所在目录**运行，用 `pwsh -NoProfile` 启动。输出放到新目录。`$root` 指向本机 Kotone 检出。试听需要已构建的 `build/dist/Kotone.vst3`、`build/f308-bench/f308_bench.exe`、FFmpeg 以及含 NumPy、mido、Pedalboard 的 Python 环境。测试宿主只负责送出 MIDI 事件、接收音频和计时。

```powershell
(Get-Process -Id $PID).PriorityClass = 'Idle'
$root = 'I:/code/IDEA/kotone'
$python = "$root/build/test-env/Scripts/python.exe"
$run = Join-Path "$root/build" ("lumereed-check-" + [guid]::NewGuid().ToString('N'))
$bank = "$run/LumeReed.kotone"
& $python ./build.py --root $root --out $run
& $python ./audition.py $bank --root $root --out $run --cache "$run/render"
& $python ./compare.py $bank --root $root --cache "$run/ab"
node ./verify_wasm.mjs $bank
& $python ./response.py $bank --root $root --out "$run/response"
```

`score.py` 是两段原创演奏，时间网格为每四分音符 960 tick。`audition.py` 先写 MIDI 再读回，向真实 VST3 按采样位置送入事件。主曲与触键示范直接写出 48 kHz、24 位立体声 PCM，未做后期处理。`compare.py` 的两段只各调一个常数增益，整段等响。

## 验证

以下步骤还需要 Kotone 主机的 `build/host` 目录、CMake 缓存中指向的 CLAP 和 Wasmtime SDK、相邻的 LLVM-C.dll，以及可供 clang++ 链接的 Windows 开发环境。运行时测试会在指定的测试目录建立本机和无 LLVM 的两个独立子目录。性能基准单独用普通优先级。

```powershell
& ./test_runtime.ps1 -Root $root -Instrument $bank -Out "$run/runtime"
& $python ./validate.py $bank --root $root --out "$run/tests" --fallback "$run/runtime/wasm/Kotone.vst3"
(Get-Process -Id $PID).PriorityClass = 'Normal'
& $python ./validate.py $bank --root $root --out "$run/bench" --bench
```

`verify_wasm.mjs` 直接运行包内 Wasm，检查 88 键全力度、弯音和长踏板。`response.py` 测量十个控件和换踏。`runtime_test.cpp` 调用 Kotone 实际文件加载器，检查后端、预设、状态复位和极端事件。`validate.py` 用未参加选音的五拍乐句做 VST3 验收，并检查控件恢复、缓冲大小和负载。
