# Luce · Arco Violin

给原样播放的钢琴 MIDI 设计的 96 声部弓弦模型。默认预设 Arco • Piano MIDI 支持独立持音、同键重叠、力度和 CC64。低于 G3 的声部保留钢琴音高，使用合成的长弦和下移的共振特性。长音自动揉弦和换弓。调制轮可加深揉弦，弯音范围为两个半音。

按 [Kotone 构建说明](../../docs/build.md) 准备 Clang、WASI、Node 和 Python。从仓库根目录运行以下命令，输出目录可替换为自己的测试目录。

~~~powershell
[System.Diagnostics.Process]::GetCurrentProcess().PriorityClass = 'Idle'
python instruments/violin/build_arco.py --out build/luce-local
~~~

输出为 Luce-Violin.kotone。加 --wasm-only 可以排除 Windows Bitcode。默认构建只写入指定目录，首次使用的 WASI 工具链缓存由 tools/pack.py 管理。

[arco.cpp](arco.cpp) 在锁定的亥姆霍兹运动附近，用弓速和弓压更新振动模态的两组正交分量。短波导模拟弓点至琴桥的有损往返，四根空弦和十二个琴体模态对总振动响应。琴桥辐射曲线参考 [University of Iowa 的小提琴运弓录音](https://theremin.music.uiowa.edu/MISviolin2012.html) 跨音高估计，并手工压低部分共振峰供和弦演奏。发声不需要录音。
