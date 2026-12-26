# 绒林的发声与复现

默认的「绒林」保留低声部支撑，泛音旋钮给中央弦同相补充第二至第六分音。合唱给中上频加入轻微时差，低音仍居中。已有外接合唱和混响时用 Insert • External FX 关闭内置合唱和房间。Classic 保留上一版默认音色。

## 发声路径

`grove.cpp` 实现 Kotone ABI v1 的 `kotone_v1`。每次落键的随机数来自确定性序列，可以从相同初始状态复现整段演奏。

1. 键速决定接触时长、触弦点、擦动强度和耦合量。两个单位面积的平滑脉冲推动弦的 14 个弯曲模态。每个模态独立存留速度与位移，频率随弯曲刚度略微偏离整数倍，损耗随模态序号和音高提高。
2. 指面沿着另七根短弦掠过，每根有自己的起振时间、偏调、损耗和左右位置。琴桥后方的一段弦用带分数延迟和低通反射的反馈回路更新。摩擦与触弦脉冲进入回路，高频在多次反射后先消退。琴板的五个固定共振也受接触与松键激励。
3. 持续声是合成层。中央弦和左右弦列的周期波形、低八度以及上方的八度与十二度声部由 `harmonics.py` 在构建时按解析谐波系数生成单周期表。实时按音高选用带宽，独立改变相位、滑音与包络。六个窄带共振器让摩擦在泛音附近持续起伏。雾声另经左右各四个共振峰，调制轮会改变峰间的平衡。
4. 按键、力度与踏板共同控制能量和阻尼。额外的激励包络、调制速度、音域补偿、拾音权重和共振峰中心频率均凭试听设置。这里没有求解真实弓毛粘滑、三维箱体或人声声道。最后的柔性饱和、八条反馈延迟线和输出限幅属于效果处理。
5. 全部声音随按键实时生成。音色里无录音、采样起音、演奏残差或示范 MIDI。演奏数据仅用于试听和验证。不同预设共用结构与控制顺序。

## 本机复现

使用与这轮相同的 Kotone 检出、现成宿主和测试依赖。开始时的检出为 `5c49e9b0f1894471a88762e506ea041904d9aaba`，验收时为 `e14db7710482d631d493ac7f8ed6e8dad3424b8c`。两者差异限于网页端和对应测试。构建只需 Python、Clang/LLVM、Wasm 工具链和检出内的 `tools/pack.py`。真实宿主渲染还要有构建好的 Kotone VST3、测试宿主、Pedalboard、NumPy、Mido 与 FFmpeg。Node 用于独立 Wasm 测试。文件加载测试读取同一检出里的 CMakeCache、CLAP 头文件和 Wasmtime 静态库。

在 PowerShell 7 无配置模式进入本目录执行。所有生成物进入临时目录。对照脚本额外读取本机上一次交付的萤簧。

```powershell
$ErrorActionPreference = "Stop"
(Get-Process -Id $PID).PriorityClass = "Idle"
$root = "I:\code\IDEA\kotone"
$python = "$root\build\test-env\Scripts\python.exe"
$previous = "I:\MusicProduction\work\LumeReed-20261213-052023\LumeReed\LumeReed.kotone"
$run = Join-Path ([IO.Path]::GetTempPath()) ("grove-" + [guid]::NewGuid().ToString("N"))
$env:PYTHONDONTWRITEBYTECODE = "1"
$env:OPENBLAS_NUM_THREADS = "1"
& $python .\build.py --root $root --out $run
$file = "$run\LumeGrove.kotone"
& $python .\audition.py $file --root $root --out $run --cache "$run\audio"
if (Test-Path -LiteralPath $previous) {
    & $python .\compare.py $file --previous $previous --root $root --cache "$run\ab"
}
& .\test_runtime.ps1 -Root $root -Instrument $file -Out "$run\runtime"
node .\verify_wasm.mjs $file > "$run\sweep.json"
& $python .\response.py $file --root $root --out "$run\response"
& $python .\validate.py $file --root $root --out "$run\check" --fallback "$run\runtime\wasm\Kotone.vst3"
(Get-Process -Id $PID).PriorityClass = "Normal"
& $python .\validate.py $file --root $root --out "$run\benchmark" --bench
& $python .\high_rate.py $file --root $root --out "$run\high"
```

`score.py` 包含《树冠下》《潮灯》及触键对照的原始事件表。前后版本和逐层对照用的短谱在 `compare.py`。宿主按采样位置发送音符、踏板和轮控。FFmpeg 只承担格式转换、测量和对照文件的编码。两段等响对照按各自完整段落测量后仅乘固定增益。

`validate.py --dev` 用开发乐句替换留出曲。默认验证使用独立的七八拍、固定种子的随机触键、不同分块和状态恢复。基准选项还包括极端的同时按键、踏板、多次重击、十个参数的自动化，以及多次重复的短缓冲留出曲。
