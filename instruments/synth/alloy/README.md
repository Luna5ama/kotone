# 合金 · Alloy

给旋律 House 的 Drop 用的独立 Midbass。一个实例承担中低频主体、上方的宽度和过载颗粒。音色实时合成，保留单独的 Sub。与 Ebon 的乐器 ID、参数和项目状态各自独立。

## 演奏

从 **Full Drop** 开始。先试 MIDI 36–47 的根音，力度约 100。需要和声时，加轻一点的五度或八度，力度约 45–55。128 BPM 下可用接近八分音符的长度，句尾再留空。外部侧链放到乐器后面。

| 预设 | 演奏和电平 |
| --- | --- |
| Full Drop | 默认电平。先定根音和节奏。 |
| Hot Current | 失真多、音头短。适合单音承担更多层次。 |
| Open Top | 亮度更高，仍有较轻的失真。 |
| Hard Keys | 加强触键，快速衰减，给切分留空。 |
| Sustain | 音头轻，留住长音。 |
| Insert 43 | 给已有衰减、均衡、镶边和侧链的通道。Level 82 的标称增益比 50 高约 13.5 dB。裸听请先降低音量。 |

## 调音

- **Body** 以 52 为转折点。向下清掉较宽的低中频，向上主要增厚 300–400 Hz。要更厚，先推 Stack，再少量推 Body。
- **Drive** 改变每个音的并行过载。每个音分别处理，和声之间的失真互调更少。**Silk** 控制 2–5 kHz 的硬边，**Air** 和调制轮提升更高的泛音。
- **Bite** 控制音高轮廓，**Grain** 让上方泛音轻微散开。**Motion** 让高次泛音缓慢变动，**Width** 控制侧声道。Width 为零时双声道相同。
- **Strike** 调整音头，**Hold** 设置持续部分的电平，**Release** 控制松键后衰减。支持延音踏板和上下两半音弯音。
- **Level** 在并行过载之后。默认 50，最大额外增益约 21 dB。调整输出电平时不必改动 Drive。

## 构建与验证

从仓库根目录执行。验证使用测试环境中的 NumPy、Mido、Pedalboard、VST3 和仓库的 f308_bench 宿主。

```powershell
python -B instruments/synth/alloy/build.py --out build/alloy
python -B tools/release.py --list
.\Build-Kotone.cmd --out build/alloy/Kotone-Alloy-Check.zip
.\build\test-env\Scripts\python.exe -B instruments/synth/alloy/verify.py build/alloy/Alloy.kotone --vst build/host/Release/Kotone.vst3 --report build/alloy/verify.json
python tests/loudness.py build/alloy/Alloy.kotone --vst build/host/Release/Kotone.vst3 --out build/alloy/loudness.json --jobs 3
```

verify.py 检查六个预设的状态往返、控制器、扫键、失真行程、低中频分区、单声道、极端复音与不同采样率下两种后端的误差。它同时记录回调耗时。低优先级的离线测试会被其他工作打断，实时性能请在正常调度优先级下单独评估。

## 设计记录

[2026-12-25 的合成与试听取舍](#2026-12-25)解释了当前的频段、叠层和电平选择。

### 2026-12-25

首版发布候选经过六轮试听。固定乐器 ID 为 `music.alloy.drop-midbass.20261225`，状态版本为 1。

- 第 1–3 轮把 365 Hz 以下的失谐声部收回，只给上方泛音分配左右声部。五度的二、三次谐波容易重合，起始相位错开后，低中频在换根音时更稳定。独立音符的激励进入四倍采样的非线性支路，去掉低频互调后再混回。
- 第 4 轮加入 Stack。低八度参与上部泛音调制和非线性激励，避免把一个额外的低八度直接叠进低频。第 5 轮重分配 Drive 的前半段，并缓存各泛音的基础转速，Motion 自动化只更新相对转速。
- 第 6 轮解决了宽频提升低中频会带回浑浊的问题。Body 增益集中到上半段。持续单音测试里从 52 提到 90，247 Hz 变化不足 0.1 dB，330 Hz 增加 6.0 dB。保留电平独立的 Insert 43，常规预设沿用统一标称电平。
- 本地验证中，默认音色在 60 组根音、五度、八度测试的 RMS 跨度为 1.32 dB。七段校准材料平均 −28.6 LUFS，最大 −8.6 dBTP。Windows 原生和 WASM 渲染差值相对原生信号低于 −92 dB。