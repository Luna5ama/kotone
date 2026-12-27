# 齐奏 · Tutti

一键触发的管弦乐重击。先用 MIDI 60（FL Studio 默认标为 C5）、力度 114 弹单音。每个键都包含几个八度，先试单音跳进。常用区间为 MIDI 48–72。重击可以用力度 110–127，穿插的短音用 75–100。

## 选择预设

在 Kotone 中打开 Tutti.kotone。Presets.wav 每 4.8 秒换一次预设，整段用同一个播放增益。

| 起点 | 预设 | 用法 |
| --- | --- | --- |
| 0.0 秒 | 齐奏 · Grand Hit | 默认。低弦加厚，铜管随后展开，低频集中在中间。 |
| 4.8 秒 | 原色 · Vintage Hit | 窄声场，鼓钹跟着键位移调，高音缩短、低音拉长。 |
| 9.6 秒 | 切分 · Short Hits | 短促连击。钢琴卷帘里缩短音符能截断尾部。 |
| 14.4 秒 | 巨幕 · Wide Stage | 加宽弦组，延长衰减，适合段落落点。 |
| 19.2 秒 | 乐池 · No Drums | 关闭鼓和钹，给编曲里已有的鼓组让位。 |

Upstroke.mid 是原创的 8 小节 C 小调短句，4/4 拍、150 BPM。将 MIDI 导入使用默认预设的通道即可重演 Upstroke.wav。开头一击后留有空拍。Grand-60.wav 和 Vintage-60.wav 是模型直接渲染的单击，可单独拖入采样器。试听 WAV 为 48 kHz、24 位立体声，导出时加了固定播放增益。插件出厂电平更低，留出叠奏余量。

## 调节

- Bass、Brass、Strings、Impact、Crash 分别管低音组、铜管、中高弦、鼓击和金属碎响。要更厚先加 Bass 或 Strings。太尖可以先减 Brass，太碎可以减 Crash。
- Span 改变整体发声时长及衰减。Tracking 调整鼓钹和音长跟键的程度。上述七个旋钮从下次触键生效。
- Gate 为零时，点一下就能放完整击，按住不会循环。升高后松键收音更快，CC64 踏板可保留尾音。Gate 只制止声源，已有的厅堂反射会自然消退。
- 关闭共用 Reverb 后将 Width 归零可检查单声道。Level 调整输出。CC1 实时提升中高频，弯音轮范围为上下两个半音。

## 声源

每键实时计算 35 组共 140 个振动模态。鼓膜冲击、管口和弦群的压力包络、失谐与损耗按组变化。三条有损延迟线经琴桥耦合，另有四个由实时信号驱动的低频共振模态。宽带摩擦、钹片和气流用程序噪声激励。房间由预设中的共用混响处理。合成器提供 24 复音，超出时优先回收较老或已经制音的声部。

这是对管弦齐击的简化建模。模态中心、相对辐射强度和包络由单击的声学特征与手工配器确定，铜管使用受激模态近似。内部没有录音、采样头或逐音残差。重复触键有轻微变化。原参考没有提供多音高、多力度演奏，因此音域扩展、力度响应、声部归属和空间都是设计选择。

## 复现

从 Kotone 仓库根目录运行。单独取得源码包时，把 Source 下的文件放在 instruments/synth/tutti/。构建依赖见仓库 docs/build.md，试听与验收另需 NumPy、Pedalboard、Mido、FFmpeg 和仓库的 f308_bench.exe。两个脚本都支持用 --vst 与 --host 指向其他路径。

```powershell
python instruments/synth/tutti/build.py --out build/tutti
python instruments/synth/tutti/perform.py build/tutti/Tutti.kotone --out build/tutti/demo
python instruments/synth/tutti/verify.py build/tutti/Tutti.kotone --report build/tutti/check.json
python tests/loudness.py build/tutti/Tutti.kotone --out build/tutti/level.json --jobs 3
```

build.py 在 Windows 默认生成含 x64 Bitcode 和 Wasm 的格式 2 乐器。加 --wasm-only 可只嵌入 Wasm。构建不需要参考音频。
