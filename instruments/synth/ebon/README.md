# 沉键 · Ebon

带钢琴质感的饱满 midbass，用于旋律型 House 的 drop。弹的是低音，能量集中在 300 Hz–2 kHz，再往上保留泛音。100 Hz 以下默认留给单独的 Sub。

先用默认预设弹 MIDI 26–45 并叠高八度，力度约 100，八分音符。侧链照常加在插件后面。

## 选择预设

Presets.wav 每 8 秒换一次预设，整段用同一个播放增益。

| 起点 | 预设 | 用法 |
| --- | --- | --- |
| 0 秒 | 饱满 · Full Body | 默认。琴槌清楚，按住时厚而平稳。 |
| 8 秒 | 巨墙 · Wide Wall | 叠弦最多、最宽。单声道播放会损失一部分响度。 |
| 16 秒 | 丝绒 · Velvet Glide | 更厚、更暗，重叠的音符会滑到下一个音。 |
| 24 秒 | 琴槌 · Struck Keys | 钢琴感最强，槌击和琴弦衰减都更明显。 |
| 32 秒 | 切分 · Short Stab | 短促，适合留空的切分节奏。 |
| 40 秒 | 全频 · With Low End | 加上低频，没有单独的 Sub 时用。 |
| 48 秒 | 过载 · Driven | 高频谐波更密，适合拥挤的编曲。 |

## 调节

- 厚度先看 Body 和 Unison。Body 管 200–500 Hz，Unison 增加中央弦两侧的四根失谐弦。
- 琴箱短反射在共用 Reverb 中调整。编曲发糊时先减 Mix。
- Drive 把分音压实，声音更密、更稳。
- Focus 推起 330–1500 Hz 的四处共鸣，在编曲里不够突出时加。
- Hammer 管触键的敲击和音头，在饱和之后起作用，不会被 Drive 压平。Tone 管高频泛音的上限。
- Keys 从平稳的合成音过渡到钢琴低音弦，衰减也随之加快。
- Weight 加入 100 Hz 以下的基音。已有 Sub 时保持为零。
- Decay 是按住时的余振，Release 是松键后的收尾。CC64 可保持，CC1 推亮，弯音轮范围为上下两个半音。
- Glide 大于零时，重叠的音符滑到新音高，同时按下的八度一起滑。没有重叠的音符照常重新触发。滑音会补回已衰减的能量，长连奏不会越来越轻。
- Width 展开左右声像，300 Hz 以下逐渐收回中央。为零时两声道相同。
- Level 50 为出厂电平，向上还有 12 dB。

## 声源

每键最多 160 个分音，每个分音有一根中央弦和四根微失谐的弦，都是独立的振荡器。频谱轮廓按 Hz 固定，像琴体一样不随音高移动。300 Hz–1.5 kHz 每个八度的能量接近，不集中在一个峰上。偶数分音稍强，单音也有八度叠奏的稳固感。起音时会补偿互相抵消的弦，短音里不留空洞。

各弦相加后左右分别饱和，再进入四条互相反馈的短延迟，长度 7–23 ms。饱和产生的 75 Hz 以下差频会被滤掉，Weight 走单独的通路。最多 12 复音，同键重按时旧音迅速止住。

## 频谱依据

厚度和宽度参考了 FL Keys 叠八度、失真加合唱式镶边的 midbass，以及两首成品 drop 去鼓后的反拍。两类参考从 300 Hz 到 1.7 kHz 都接近平坦，两侧与中央的能量相当，八分音符内几乎不衰减。成品里混有和弦与主奏，只能当作整体倾斜的参考。乐器内没有录音或逐音数据。

2026-12-24 的两次失败：

- 第一版以 bass 分离轨为准，能量落在 110 Hz 以下，成了 Sub。分离轨把 300 Hz 以上的 midbass 归进了其他乐器，不能用来判断这一层。
- 第二版只取居中、不与和弦重叠的分音作依据。这种取法漏掉了偶数分音、低中频和两侧，做出来集中在 600–1100 Hz，单薄而且几乎单声道。

`verify.py` 检查 120 Hz 以下和 300 Hz–2 kHz 的能量占比，并在 MIDI 28–45 的每个根音上检查 200 Hz–4 kHz 没有空缺的八度。

## 复现

从仓库根目录运行。构建依赖见 [docs/build.md](../../../docs/build.md)，试听与验收另需 NumPy、Pedalboard、Mido、FFmpeg 和 f308_bench.exe。

```powershell
python instruments/synth/ebon/build.py --out build/ebon
python instruments/synth/ebon/perform.py build/ebon/Ebon.kotone --out build/ebon/demo
python instruments/synth/ebon/verify.py build/ebon/Ebon.kotone --report build/ebon/check.json
python tests/loudness.py build/ebon/Ebon.kotone --out build/ebon/level.json --jobs 3
```
