# 浮声 · Aeria

把 Aeria.kotone 拖到 Kotone 面板。先用默认的 Intro U，弹 MIDI 66（FL Studio 默认标作 F♯5）或 62（D5），力度 90–105。把音符起点放在鼓进来之前三拍。128 BPM 时三拍为 1.406 秒。女声从远处浮出，快到落点时才有明显的气声。默认继续按住可以延长，松键会留下短尾音。

## 选预设

Presets.wav 用同一颗长音逐个切换，五段共用同一个播放增益。

| 起点 | 预设 | 用法 |
| --- | --- | --- |
| 0 秒 | Intro U · 浮声 | 默认的圆口长音。想要一声悠长的「呜」先试这个。 |
| 4 秒 | One Shot · 倒吸 | 点一下就能完成三拍渐强，在落点自动收音。不会循环。 |
| 8 秒 | Open E · 轻咿 | 嘴形靠前，高处有一层亮的「咿」。 |
| 12 秒 | Soft Pad · 长音 | 起音 248 毫秒，和弦衔接更快，松键后保留更长余音。 |
| 16 秒 | Dry Voice · 近声 | 收窄声场，关闭厅堂，适合在混音器里接自己的效果。 |

Intro U.wav、One Shot.wav 可以单独试听。First Light.mid 是为此音色写的八小节试奏，4/4 拍、128 BPM。用默认预设播放，开头是单音，接着是和弦，第五小节开始推调制轮再收回。First Light.wav 保留了最后的混响。试听按整段增加了固定播放增益，插件本身留有叠奏余量。

## 自己调

- **U → E** 从圆口的「呜」移向「咿」。先在 5–25 之间找柔和的口型，想更亮可试 75–95。CC1 调制轮可以边按边推。
- **Swell** 控制倒吸感。往下调，声源更早出来。往上调，气流和泛音在后半段展开。**Air** 单独调气声。
- **Sync** 以四分音符为一拍，可选半拍到八拍。切到 ms 后用 **Rise** 自定毫秒数。宿主没有发来速度时使用 128 BPM。**End** 选择保持或自动收音。这三项在下一次按键生效。
- **Release** 控制保持模式的松键衰减时间，显示值为声源约衰减 60 dB 的时间。CC64 延音踏板可以延长保持模式的音。自动收音模式按设定拍数走完，即使提前松手也一样。
- **Motion** 控制细小的音高漂移与泛音运动，**Vibrato** 调长音揉音。弯音范围为上下两个半音。
- **Width** 归零可听单声道。**Space** 归零可关闭厅堂返回。**Level** 控制总输出。

## 实现

24 复音，每个音由十二个带限分音、简化的声门激励谱和可移动的声道共振峰构成。四路正交分量独立扩散，另有经过带通滤波的气流噪声和八路反馈延迟网络。慢变化按每秒 750 次计算并逐采样插值，拍数按实际播放的采样点累积。反转感来自渐强、共振峰、气声与扩散随时间的变化。乐器不读取录音，不用切片，也无需预读之后的 MIDI。

这是合成的人声质感。持续演奏、力度响应和口型过渡是为了可弹奏性而设计的。最接近开头的范围为 MIDI 60–72，低音区更像合唱，高音区更像气声合成器。

## 构建和验收

从 Kotone 仓库根目录运行。单独拿到交付包时，将 Source 里的代码放在 instruments/synth/aeria/。使用仓库 docs/build.md 所列工具链。演奏和插件验证还需要 NumPy、Pedalboard、Mido、FFmpeg 和 f308_bench 测试宿主。用 --vst 指定已安装的 Kotone.vst3，用 --host 指定测试宿主。

```powershell
python instruments/synth/aeria/build.py --out build/aeria
node instruments/synth/aeria/sync.mjs build/aeria/Aeria.kotone
python instruments/synth/aeria/perform.py build/aeria/Aeria.kotone --out build/aeria/demo
python instruments/synth/aeria/verify.py build/aeria/Aeria.kotone --out build/aeria/check --peer build/dist/LumeGrove.kotone
python tests/loudness.py build/aeria/Aeria.kotone --out build/aeria/levels.json --jobs 3
```

build.py 在 Windows 上打包 x64 Bitcode 与 Wasm。加 --wasm-only 可以仅生成便携模块。重建不依赖任何参考音频。

## 2026-12-25 · 首版

基于 Kotone d3ee3c4 工作区的 ABI 1 和格式 2。初版共振偏直，换键后偶尔显得单薄。保留独立的分音运动，限制持续的能量偏移，并让首次触键的扩散规律在移调时保持一致。倒吸与持续分成两种按键响应。保留最后一小段气流上扬，随后回落，避免长按时气声一直过强。节拍累计从分段预测改为逐采样计数，修正渐强中途变速时自动收音的偏移。
