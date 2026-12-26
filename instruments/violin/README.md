# Luce II · Arco Violin

给钢琴 MIDI 直接演奏的 96 声部弓弦模型。默认 Arco • Piano MIDI 使用原始音符、力度和 CC64，支持独立持音、同键重叠和踏板。低于 G3 的声部保留原音高，用长弦和下移的琴体辐射曲线扩展。高音也保留原音高，减少过高的泛音。持音自动揉弦和换弓。调制轮可加深揉弦，弯音范围为两个半音。

## 演奏

- Arco • Piano MIDI 兼顾快速重复和持续旋律。Cantabile • Solo 的揉弦更明显，收弓更长。Silk • Chamber 适合密集和弦。
- Legato 控制相邻音的弓速、弦的振动、指尖换位和揉弦衔接。调到零后独立起弓。Body 改变琴体辐射和弦的第二个横向振动分量。Release 处理抬弓后的衰减，Room 控制室内反射。
- 同一采样点的和弦不做换指。相邻音高的旋律可隔一个小间隙或略微重叠，模型不等待后续事件，也不会自动截掉仍按住的键。快速琶音和交错声部的判断有歧义。
- 沿用 Luce II 的乐器 ID、三个预设 ID 和原有九个控件的顺序。新增的 Harmonics 在下次起弓时改变第二至第六分音的辐射，Ensemble 给中上频加入轻微的多路时差。
- 默认音色保留快速起音和较饱满的琴身。使用外接合唱与混响时选 Insert • External FX，内置合唱和房间都会关闭。Classic 保留上一版的默认设置。

## 构建

按 [Kotone 构建说明](../../docs/build.md) 准备 Clang、WASI、Node 和 Python。在仓库根目录使用 PowerShell 7 无配置运行。

~~~powershell
[System.Diagnostics.Process]::GetCurrentProcess().PriorityClass = 'Idle'
python instruments/violin/build_arco.py --out build/luce-ii-local
~~~

构建文件名为 Luce-Violin.kotone。发布时可直接命名为 Luce-II.kotone。加 --wasm-only 可以排除 Windows Bitcode。构建只写入指定输出目录，首次使用的工具链缓存由 tools/pack.py 管理。

## 物理模型

[arco.cpp](arco.cpp) 在锁定的亥姆霍兹运动附近，用弓速和弓压更新各模态的正交分量。短波导模拟弓点至琴桥的有损往返。第二个横向振动分量受琴桥负载影响，具有不同的建立速度、相位和损耗。四根空弦、桥后弦段和十二个琴体模态由所有声部共同驱动。收弓时高次泛音先衰减。使用平均化的弓弦摩擦模型，无法模拟所有失稳和换弦动作。

琴桥辐射曲线参考 [University of Iowa 实琴音阶](https://theremin.music.uiowa.edu/MISviolin2012.html) 和 [QMUL 录制的巴赫 Allemanda](https://commons.wikimedia.org/wiki/File:Bach_Partita_2_-_Allemanda_-_18-04-2013.ogg)，从跨音高的泛音趋势估计后手工调校。发声不需要录音。
