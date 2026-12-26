# 呼声 Holler

把 `Holler.kotone` 拖到 Kotone 面板，选 **远呼 · Intro Call**。用 MIDI 76（以 C4 为中央 C 时是 E5），力度 100，按约 375 毫秒。每次按键只发一声，自带先低后高的挑音。配套 MIDI 在 128 BPM 下每小节触发一次，共三次。键盘上的八度名称因宿主而异，按 MIDI 键号最可靠。

## 演奏

- 建议从 MIDI 69–81 开始。低八度会变成更厚的低喊，高八度会偏尖。
- 上挑 Scoop 改变滑音的幅度。发音时长 Length 改变整个开口动作的快慢。短按可提前收音，长按也会自然消退。
- 口型 Vowel 往左收圆，往右张开。发力 Push 和调制轮 CC1 可以加强高次谐波。气声 Air、叠唱 Crowd、颤动 Drift 分别控制呼吸、人数感和音高起伏。
- 回响 Space 管混响和反射的总量，余响 Tail 管衰减。宽度 Width 归零可检查单声道。弯音范围上下两半音，支持 CC64 和 12 音复音。
- 三次短按与预设轮播都是插件直出后统一提升试听音量。导入 DAW 时保留了与其他 Kotone 乐器接近的默认电平。

| 轮播起点 | 预设 | 适用场景 |
| --- | --- | --- |
| 0 秒 | Intro Call · 远呼 | 带立体声回响的短喊 |
| 4 秒 | Dry Call · 近声 | 相同声源，关闭空间，适合外接效果 |
| 8 秒 | Uh · 短喊 | 较快、较开口的切分 |
| 12 秒 | Woo · 圆口 | 较柔和的滑音 |
| 16 秒 | Gallery · 齐呼 | 较厚的群声和长尾 |
| 20 秒 | Open Voice · 直音 | 上挑归零，用键盘或弯音控制 |

## 声音与验证

四条独立的周期声源模拟声门激励。每条都有自己的开口时机、气压和音高变化。动态共振峰塑造元音，两路带通共振给湍流气声着色。声像来自各声部及其相位分量，后级用八条反馈延迟和四条较晚的反射路径。音高和共振轨迹根据混音中的重复声响近似拟合。乐器不含录音、采样、固定乐句或外部运行数据。

## 2026-12-25 调音记录

初版的高频上挑被低声部盖住，回声也偏短。最终保留约 0.12 秒出现的第二次开口，减弱高音落下后的亮度，并增加较晚的扩散反射。在起音后 790 毫秒内，按七个时间窗比较四个主要频段的相对能量，平均绝对偏差由初版 4.11 dB 降至第五版 1.85 dB。这是对同一组提取信号的拟合，单独听仍有偏圆、偏哨音的合成感。

## 从 Kotone 仓库根目录复现

需要仓库的 Clang、WASI、Node.js 和 Python 环境。试听与测试使用 NumPy、mido、Pedalboard、FFmpeg 及已编译的 VST3 测试宿主。可通过 `--vst` 改用已安装的 Kotone.vst3。

```powershell
python -B instruments/synth/holler/build.py --out build/holler
python -B instruments/synth/holler/perform.py build/holler/Holler.kotone --out build/holler/demo
python -B instruments/synth/holler/verify.py build/holler/Holler.kotone --out build/holler/validation.json
```
