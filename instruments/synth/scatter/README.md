# 碎步 · Scatter

跟随工程速度的超级锯齿爬音。按住和弦，它按挡位逐个弹出，左右交替。每个预设会载入自己的共用序列与效果。

## 选择预设

| 预设 | 用法 |
| --- | --- |
| 碎步 · Saw Arp | 默认。十六分上行，左右交替。 |
| 居中 · Centred | 同一个声音，Spread 为零。 |
| 乒乓 · Ping Pong | 更短，完全分到两侧。 |
| 攀升 · Two Octaves | 两个八度来回走。 |
| 三连 · Triplet Roll | 八分三连，音更长。 |
| 冲刺 · Riser | 三十二分跨三个八度。调制 EQ 第六段的高切频率可做上升。 |
| 脉冲 · Chord Pulse | 每一步整个和弦齐奏。 |
| 素胚 · Raw | 关掉失真和均衡，留给 Mixer 上的效果器。 |

## 爬音控制

- Rate 是一步的时值，从 1/1 到 1/64 共七挡。Feel 把它改成附点或三连。自动化换挡会落回同一套节拍网格。
- Gate 是音长占一步的比例，5%–200%。超过 100% 时前后音重叠。
- Pattern 选走向，包括上行、下行、上下、下上、按键顺序、随机和齐奏。放在「关」时像普通音色一样弹。
- Octaves 把和弦向上重复。Swing 推迟每组的第二步。
- Spread 让第一个音偏左、第二个音偏右，依次交替。0 居中，100 完全分开。

所有键都是新按下的时候从头爬。换和弦时有共同音就接着走。CC64 可以保持和弦，弯音轮范围为上下两个半音。

## 音色控制

- Detune 控制 32 个锯齿波的音高差，Upper 控制高八度层。Snap 控制起音的滑入幅度，Release 控制收尾。
- 效果页默认顺序为 Chorus、Distortion、EQ。Fat 的 Drive 和 Output 分别调推动量和输出电平。
- EQ 第一段低切，第六段高切。Raw 默认旁通失真与 EQ。
- Level 50 为出厂电平，向上还有 24 dB。

## 复用爬音

节奏、走向和左右交替由宿主的共用序列器处理。[出厂转换](../../../tools/factory_rack.py) 把每个预设的七个爬音参数写入机架。见[构建说明](../../../docs/build.md#挡位控件与爬音)。

## 2026-12-26 之前的声音依据

声源、包络、合唱、失真和均衡对照一段 Sylenth1 爬音测量，曲线由通用滤波公式和自写的压缩削波得到，没有采样。128 BPM 下用同一段和弦、Spread 为零比较整条链，各频段大多相差 1 dB 以内，15 kHz 以上略亮。原声整体偏右，这里以中央为准。

## 复现

从仓库根目录运行。构建依赖见 [docs/build.md](../../../docs/build.md)。

```powershell
python instruments/synth/scatter/build.py --out build/scatter
python tests/arp.py
python tests/loudness.py build/scatter/Scatter.kotone --out build/scatter/level.json --jobs 3
```
