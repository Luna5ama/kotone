# D274 · Resonance

<a id="current"></a>
## 当前版本

默认 **Recital** 以舞台立体声话筒为目标。**At the keys** 面向琴凳位置，适合耳机和连续踏板。**Recital · 2026-12-13** 保留上次出厂音色，**Classic** 保留更早的版本。旧工程可以继续带着原来的模型状态播放。若要换用本版，重新加载 D274 后选预设。模型相同的旧文件和新文件共用乐器 ID，请勿将两份同时放进音色目录。

- 常规开关踏板使用 Recital，CC64 在 63 和 64 之间切换。连续踏板可用 At the keys，它的 Half pedal 为 0.46。CC1 控制弱音踏板。
- 在 Recital 里只改 Player position 可单独改变听位。切换至 At the keys 还会改变房间、反射、踏板等设置。String voicing、Player position 和 Longitudinal 从下一次触键起生效。
- Open strings 控制开放低音弦的高阶共鸣和中音延续，受 Sympathetic 总量控制。和声密集、长踩踏板时可先将 Open strings 从 1 降至 0.5。Longitudinal 主要影响强奏的缠弦区。
- 本机建议从 48 kHz、256 帧开始。高采样率或持续满复音时请增加缓冲。实测范围和取舍见[2026-12-25 的建模记录](#20261225)。

## 构建和回归

发行入口是本目录的 D274.instrument.json。用 Kotone 根目录下的 Build-Kotone.cmd 构建全库。出厂值同时受 tools/factory.py 管理，导入只有 27 个控件的旧版时保留原校准。原始录音不参与编译或发声。按仓库约定，校准头文件放在本目录已忽略的 .local 下。单独检出 Git 后还需从相同版本的本机源码归档恢复这 10 个头文件。

- 基础模型用 D274Modes.h、StrikeLevel.h、BridgeRise.h、CaseModes.h 和 VoiceBalance.h。
- 本次新增 AxialModes.h、Response.h、Perspective.h、Rim.h 和 Regulation.h。

在 Kotone 根目录执行以下检查。Python 环境需有 NumPy、mido 和 pedalboard。宿主沿用 tests/f308_bench.py 的 VST3 SDK 测试程序。若尚未构建，先按该程序的 --sdk 和 --base 参数编译。将命令中的路径换成对应文件。

~~~powershell
python tools/release.py --list
python tests/factory_bank.py "path/to/D274.kotone"
python instruments/piano/d274/verify.py "path/to/D274.kotone" --vst "path/to/Kotone.vst3" --previous "previous/D274.kotone"
~~~

没有旧包时可省略 --previous。加 --full 可在 44.1、48、96 kHz 下对两种听位逐键测完所有非零力度。每音独立重置，比较第 20–180 ms 的双声道均方根和单声道混合损失。快速检查覆盖 B1 的采样率问题、高音弱奏的力度反转、半踏板和旧预设。此测试不度量人耳的音色偏好。

<a id="20261225"></a>
## 2026-12-25 的建模记录

[返回当前版本](#current)

从 2026-12-13 Recital 出发，代码基线见 91b4538 的 D274。入选实验 P，Windows x64 工厂包 SHA-256 为 7a685cbd461f9e7679b75db5cbe62d1931ec4445cbf04f32aa338b799b7c3534。保留原乐器、结构、预设 ID 和控件 0–26 的顺序。追加 4 个控件和 2 个预设。兼容模式仍走旧的接触计算，旧 Recital 与 Classic 的测试乐句可以逐样本复现。

### 为什么改

[普林斯顿的 bitKlavier Grand](https://bitklavier.com/the-bitklavier-grand/) 在同一架 Steinway D 上同步录制了不同位置。Stage Lid ORTF 用来校准舞台听位，Harp Omni 和 Piano Bar 帮助辨认多个位置都能测到的窄峰。新增 Binaural 用于琴凳听位。四者共用演奏，不能当成四架琴。署名和录音许可见 [CREDITS.txt](../../CREDITS.txt)。本机 Galaxy Pianos II Steinway 的 Kontakt 单音仅用于交叉检查。

- B1 在部分采样率下增大力度反而变弱。新版以 144 kHz 积分琴槌接触，再按设备采样率传递压力。修正了弱奏低音冲击过亮的问题。试验 M 对整个高频施加衰减，损失了冲击后的细节，O 将处理限制到最快的冲击分量。
- 低音横振乘积在倍频和和频处激励纵向响应。Longitudinal.h 每键最多计算 16 项，保留力度、接触谱和弦刚度的影响。它是降阶近似。Harp.h 将开放弦的高阶共鸣扩展到 288 个模态，并在琴桥输入中扣去本弦。Treble.h 在多次敲击间保留 12 个高音响应的相位。制音毡按分音和踏板间隙改变损耗，压实后不重复延长尾音。
- 早期耳位投影在强相消处丢失过多的单声道能量。H 仍有 3 处力度反转。I 校准逐键、逐力度的声道能量。J 在响应低到可忽略时停止更新部分模态，压力片段与 I 的差值为 −127.14 dBFS RMS。P 修正了重复作用的击弦响应并收束踏板后段。
- 振动、耦合、衰减和制音实时更新。点位之间的插值、分音的复数立体声投影、声部增益和房间着色属于拟合或经验近似。音色包不含录音、冲击头切片或逐音残差。

### 保留与不足

同一套 30 个键，每隔小三度一个，按既有映射将 16 层分成拟合 10 层、开发 3 层、冻结后检验 3 层。后者对应 MIDI 28、89、113。Stage 先前已有使用记录，本轮只作回归。Binaural 这三层本轮留出。力度映射未经演奏者的实测槌速标定。

| 舞台回归，绝对误差中位数 | 12 月 13 日 | 本版 |
|---|---:|---:|
| 1–38 ms 分频带 / dB | 2.10 | 1.75 |
| 40–380 ms 分频带 / dB | 1.49 | 0.96 |
| 40–380 ms 前六个分音 / dB | 1.15 | 0.57 |
| 0.4–5 s 分段尾音 / dB | 1.35 | 0.86 |
| 峰值时刻 / ms | 5.36 | 4.09 |
| 相对峰高 / dB | 0.40 | 0.43 |

频谱相对每音 20–180 ms 电平。30 键中有 29 键的主体频带误差降低。MIDI 92–101 和 102–108 的尾音误差分别由 2.07、2.94 增至 2.32、3.11 dB，有效测点也更稀少。对照耳位录音，旧版、当前 Recital 和 At the keys 的主体误差依次为 3.58、3.36、2.17 dB。另一台琴的踏板研究音例表明，全踩时中音共振可能偏多。上述数值只覆盖相应的琴与话筒。

本机安装后的 VST3 在 67,056 次独立触键中未测到力度倒退。48 kHz、256 帧下，40 秒原创钢琴曲循环三次，两种听位各 22,722 块均按时完成。128 帧下耳位有 2 块超时，96 声部压力测试也有超时。测试由 SDK 宿主离线计时，未覆盖带其他插件和音频驱动的整条工作站链路。
