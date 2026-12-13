# Kotone Windows x64 本地试用

## 在 DAW 中演奏

关闭需要更新的宿主后，将插件目录 Kotone 整个复制到 Windows 的 VST3 目录。常见路径为 `C:\Program Files\Common Files\VST3\Kotone`。格式 2 只需 Kotone.vst3。可选的 LLVM-C.dll 与插件放在同一目录，启用本机 Bitcode 和旧包兼容。乐器目录可以放在其他位置。扫描 VST3 乐器，添加 Kotone，点 Load 或拖入一个 .kotone 文件。首次打开内置 Glass FM。

乐器会执行本机代码。只打开自己制作或确认可信的乐器文件。这个试用版未签名，无进程隔离。VST 是 Steinberg Media Technologies GmbH 的商标。

- 点预设栏两端的箭头切换，底部箭头翻页。水平拖动改变数值。控件说明写在滑杆下方。
- K001 到 K128 是 DAW 参数槽。以槽号确认绑定，DAW 可能缓存显示名称。右键点控件可选择新槽。重绑会改变已有包络控制的对象。
- 插件面板打开时跟随从磁盘加载的同一乐器。文件写完后更新，损坏的清单保留上一次可用声音。重新加载会重置发声状态，避免在长音中切换。工程保存时内嵌正在生效的版本。重开后先用工程快照，重新 Load 才恢复文件跟随。
- Export 导出当前预设的独立乐器，包含选中结构的代码和当前参数值。另选文件名可以保留原来的预设库。不要在自动化播放中导出，当前控制值可能来自包络。

## 本地验收乐器

| 文件 | 演奏方法 |
| --- | --- |
| Glass | 先试 Clear 和 Bell，再切换到双算子组的 Chime。调节 Brightness 和 Decay。 |
| Wire | 在 Wood 和 Wire 之间切换，调节共鸣板耦合。 |
| Piano | 试用 Concert、Felt 和 Open lid，调整琴槌硬度和同音弦拍频。 |
| F308 Model | 独立校准的 88 键钢琴，支持力度、延音踏板和弱音踏板。详见 [F308](f308.md)。 |
| D274 | 从 Recital 切到 Close touch 和 Distant rows，比较琴槌、琴体与空间。 |
| Luce-Violin | Arco 适合钢琴 MIDI。用 Cantabile 弹连音，调制轮可加深揉弦。 |
| LumeReed | 萤簧。用 Glow 调整泛音，试着按住和弦并推起调制轮。 |
| LumeGrove | 绒林。Root 控制低弦，Choir 控制稍后浮出的合声。 |

内置乐器按[统一的出厂电平](build.md#出厂响度)打包。要在旧工程里试听新电平，先保留工程副本，再用 Load 重新打开新版乐器包。

## 范围

已用独立 VST3 宿主检查有无 LLVM 动态库时的音频和工程恢复，并验证了隐藏面板的预设、重载与重绑。尚未在 FL Studio 内验收。建议先在工程副本试用。
