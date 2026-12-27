# 极光 Aurora · Drop Leads

`Leads/Aurora.kotone` 是一件可演奏的合成乐器。前 11 个预设是旋律主体，12 和 13 可另开一轨演奏应答。构建过程只用解析振荡器、手调参数和 Kotone 的效果架，无需参考录音或外部采样库。见[音色取舍与验证记录](#decisions-261226)。

## 演奏

从预设菜单选择完整音色。Wave 只决定下次落键使用哪组振荡器，保留已有旋钮值、连奏与效果。弯音轮范围为上下两个半音，CC1 加深揉音，CC64 延音。01、06、08 可弹和弦。其余预设分开弹会重新起音，按键交叠时沿用原声部滑入下一音。

| 编号 | 预设 | 建议 MIDI 音区 | 起手动作 |
|---|---|---|---|
| 01 | Hanging On | 65–78 | 亮音头接宽锯齿，句尾可加低五度 |
| 02 | Remember | 70–81 | 短滑音，听下方空心的低八度 |
| 03 | Pushed Down | 72–85 | 长音间留出空隙，让深混响接拍 |
| 04 | Ignite | 70–81 | 连奏滑入，Lower 托住高音 |
| 05 | Limitless | 67–79 | 分开点奏，重音重新触发 Strike |
| 06 | Alive | 60–71 | 稍低音区叠一层力度较轻的和声 |
| 07 | Candyland | 71–85 | 断奏，音头从上方向下落。低八度默认关 |
| 08 | Calling | 61–74 | 两至三音和弦，顶音稍重 |
| 09 | Melomania | 65–77 | 高八度晚于主体打开，Lower 带出低层的奇次谐波 |
| 10 | Puzzle | 69–84 | 上滑起音，Bend 靠近零可减弱滑入 |
| 11 | Synergy | 60–71 | 175 BPM 短句，空拍留给 13 |
| 12 | Calling · Vowel | 66–74 | 120–180 ms 元音，配 08 使用 |
| 13 | Synergy · Lift | 73–83 | 150–220 ms 上挑，配 11 使用 |

六层可独立调到零。Core 管中心定音，Unison 管十二个侧向声部，Upper 和 Lower 管两个八度，Strike 管短音头，Noise 管随音高和力度变化的气声。Width 处理效果前的宽度，Detune 处理齐奏的音高分散，Air 调高次谐波。Attack 和 Release 控制直接声，混响衰减在效果页调整。

Space 的出厂值为 100%。它同时调节延迟、混响与效果前的增益补偿。在出厂路由下设为 0 可去掉两种空间效果，保留启用的合唱、饱和和 EQ。若已手改效果页的基础混合量，路由会在新的基础上偏移。需要完全干净的分层时再旁路染色效果。与编曲同步的侧链留给工程。

## 构建和测试

在 Kotone 根目录运行。先按[项目构建说明](../../../docs/build.md)准备 Clang、WASI sysroot 和 Node.js。Python 试奏和验证使用 numpy、scipy、mido、pyloudnorm、pedalboard。下面把 `$vst` 指向实际使用的 64 位 VST3。

```powershell
$src = 'instruments/synth/aurora'
$out = 'build/aurora'
$vst = 'C:/Program Files/Common Files/VST3/Kotone/Kotone.vst3'
python -B "$src/build.py" --out $out
python -B "$src/verify.py" $vst "$out/Aurora.kotone" "$out/levels.json" --full
python -B "$src/perform.py" $vst "$out/Aurora.kotone" "$out/Audition"
python -B "$src/build.py" --out "$out/direct" --direct-20
python -B "$src/verify.py" $vst "$out/direct/Aurora Direct.kotone" "$out/direct/levels.json" --full
python -B "$src/build.py" --out "$out/portable" --wasm-only
```

[build.py](build.py) 从 [voicings.py](voicings.py) 生成数值表并编译 [aurora.cpp](aurora.cpp)。乐器 ID 为 `music.aurora.drop-leads.20261226`，结构 ID 为 `aurora`。请保持现有旋钮顺序、预设 ID 和空间路由的语义 ID。发行入口只生成库内版。直出版使用独立 ID 后缀 `.direct`，每个预设的固定输出增益比库内版低 7.2 dB。

[verify.py](verify.py) 在 48 kHz 立体声插件输出下用 MIDI 60、力度 100、持音 2 秒和尾音 1 秒校准。保留预设效果，使用[固定增益表](../../../tools/factory_levels.json)。库内版按通道衰减 5.2 dB 后的 −18 LUFS-I 检验，直出版按插件输出 −20 LUFS-I 检验。四倍过采样估算真峰值。`--full` 还覆盖效果路由、低电平分层回拼、不同力度、控制器、快速抢音和多采样率。发行分类和通道响度由[发行测试](../../../tests/release_build.py)与[全库响度测试](../../../tools/check_loudness.py)分别检查。

[perform.py](perform.py) 输出 48 kHz、24 位立体声 WAV 和原创演奏 MIDI。`Aurora - Quick.wav` 每 4 秒一个预设。`Aurora - Dry Wet.wav` 每 8 秒换一个，先去空间 4 秒，再带空间 4 秒。两条总览分别匹配到 −19.5 LUFS-I，峰值受限时保留余量。各自的 Study 文件用同一段 MIDI 渲染两遍，保留固定增益。双轨文件另有合奏总增益，见生成的 `Duos.json`。没有传递宿主速度的离线渲染器会按 MIDI 的微秒拍长把回声换算为毫秒，音色包内仍使用同步时值。

发行检查可运行 `python tools/release.py --list`，再按项目说明执行 `.\Build-Kotone.cmd`，最后运行 `python tests/release_build.py <发行包路径>`。默认安装只需库内版。高复音叠录建议从 512 帧缓冲开始。启用高切时，保留第六段并关闭前五段空闲滤波器，见[尾音耗时复测](#eq-261226)。

<a id="decisions-261226"></a>

## 2026-12-26 · 首版取舍

适用范围为 Kotone 0.6.2、Aurora 第 1 版，基于 `54f7289`。以下是[当前演奏与构建说明](#演奏)所用的决定。

- **发声与时序**。第一版持续音过于集中。比较相同音区的孤立起音、长音与单声道后，保留每组独立的起伏和音头开合。02、04、09 有较稳定的低八度证据。07 下方成分并不总随旋律移动，默认关闭。08 与 11 的应答可独立演奏，避免将一次演奏固定到所有按键。
- **空间和带宽**。整混里的高频截止也可能来自编码或母带。06、09、10 用第六段 EQ 留下可旁路的高切，04、08 仅准备频点。03 在两个段落中比较后用半拍回声。11 以 175 BPM 的一拍保留约 343 ms 的间隔，改按 87.5 BPM 计拍时将其切换为八分音符。12 使用合成元音，13 的上挑约需 90 ms。
- **运算**。每个按键按音高生成 512 点带限周期。16 个声部共享 48 份不可变缓存，包络和相位独立。原速与两倍速交接时曾在弯音中出现短峰，修正半采样时刻的权重后，26 个测试与恒定两倍速参考在 12.7 kHz 以下的最大残差低于 −76 dBr。试过的多项式方案增加内存且没有稳定的速度收益，保留现有插值。
- **复核**。Windows 原生和便携模块在 13 个预设上的试奏残差均低于 −139 dBr。厂设测试中，关闭空间与手动关回送的残差低于 −127 dBr，六层低电平回拼低于 −136 dBr。非线性效果和峰值保护会改变分层相加的结果，比较分层时应在效果前求和。

<a id="eq-261226"></a>

## 2026-12-26 · 尾音耗时复测

Aurora R2 修正了首版的 EQ 配置。09 和 10 的慢帧集中在松键后。单独旁路延迟、混响、高切和空闲段后，确认开销集中在无增益变化的滤波器。04、06、08、09、10 将前五段类型设为 Off，保留第六段的频点和启用状态。仅改预设参数，不改 DSP、混响长度或现有自动化。

以 Windows 原生 VST3、48 kHz、512 帧、相同的十六次单音触发为例，10 的处理耗时第 99 百分位由 3.93 ms 降至 1.32 ms，09 由 2.78 ms 降至 1.20 ms。06、09、10 的音频逐样本相同。用 [perform.py](perform.py) 重新生成的 68 个文件与 R1 逐字节一致。最终版在本机用 256 帧弹单音、四音和弦未见超时，16 音压力测试出现过超时。结果与主机负载相关，设置建议见[构建和测试](#构建和测试)。
