# Fotufilm for Windows 1.19.0-w1

跟随上游 **v1.19**（2026-12-09，`38c01b9`）。这一版的重点是负片：读数链路整体重做，曝光表按
画面分区与亮度分档，灰阶改为按胶片自身的灰阶量，卷的测量与共享进了界面。Windows 侧不含
Vogel 引擎，渲染引擎选择器里只有 Halide。

## 负片读数重做

上游把扫描负片的读数换了一代（`reading = 2`）。旧的编辑仍按旧读数出图，面板里会给出
「更新读数」；新打开或新导入的负片走新链路。这一代的变化：

- **密度去噪**：先负片密度域里滤掉染料云彩色噪点与蓝通道暗部斑块，再做印刷。面板新增四个
  控件——彩色噪点、颗粒平滑、细节保留、噪点尺度，默认值 0.5 / 0 / 0.5 / 0.5。
- **片基取样三选**：透射片基（点选或框选）、背光（点空白灯箱，自动扣橙色色罩）、估计。
  上游把眩光（flare）与片基分开测：有片夹时按片夹四周测，没有就是零。
- **平衡模式**：本帧 / 整卷 / 不校色。整卷平衡用卷内所有帧的综合结果，单色画面不会被拉灰，
  黄昏保持暖；每帧仍保留自己的曝光。
- **两点交叉**：新增红斜率、蓝斜率与「清除中性点」，用来压过期片与显影漂移造成的交叉
  （阴影偏绿、高光偏品红）。
- **通用负片**：`generic-c41` 与 `generic-bw`，用于未知、过期、未收录的片种。
- **Normal（不加胶片）**：现在按 gamma 0.6 加趾部出图，透明片基显黑、最密处显漫射白，
  不再是线性反相的一版灰。

## 曝光表按面与亮度分档

`Stages/Exposure.h` 与 `Sampling.h` 的曝光 LUT 从单一表改成 **3 个画面分区 × 11 档亮度**，
取样按画面所在的分区与亮度取相邻档插值。因此本版**全部 Halide 内核重新生成**（52 个 Vulkan
变体 + 一套 CPU 回退核），旧内核与本版 Swift 不配套。

## 灰阶按胶片自身

灰阶不再一律按数字参考量，改按该胶片自己的灰阶；同一组参数在深色胶片上的观感与 Mac 版一致。

## 卷（Roll）

- 负片库按卷测量色平衡，结果记在卷上；卷内每帧默认用卷的结果，也可单独切回本帧。
- 胶卷列表与照片条显示卷的分组，条上每帧带测量状态。

## 界面

- 新增 154 条中文文案（负片面板、负片可视化图、卷面板、设置里的渲染引擎等）。
- 设置 → 通用里出现「渲染引擎」。Windows 只列出 **Halide (Vulkan)**；上游的 Vogel 引擎只有
  Metal 与 WebGPU 后端，本移植不声明该目标，所以选择器里不会出现它，旧的 `renderEngine`
  存档值会被忽略。
- 导出对话框支持「导出库里选中的照片」，不必先打开。

## 不含

- **Vogel 引擎**：只有一个 Metal（macOS）与 WebGPU（浏览器）后端，Windows 没有可用的编译目标。
- 浏览器端导出、Linux Resolve 链接、OFX 引擎选择：与 Windows 无关或依赖 macOS。
- 未发布的 `origin/main`（DJI D-Log、Nikon N-Log、StreamSession 颗粒图集）不在本版。

## 已知问题：洋红杂点（本版只记录，未修）

判定与复现见 `docs/known-issues.md`。结论：这一版没有改变根因。

## 构建

- 上游 **v1.19**（`38c01b96`），移植版本号 `1.19.0-w1`。
- Halide 内核按本版重生成：52 个 Vulkan 变体 + 一套 CPU 回退核（`aot-windows-119`）。
- CPU 基线仍是 AVX2；没有 Vulkan 显卡时自动改用 CPU 出图。
- 单文件便携版：`Fotufilm-1.19.0-w1-win64.exe`，111,384,626 B（106.2 MB），
  SHA-256 `30401EB9…3A1669`；诊断版 `-debug.exe` 111,400,037 B，`FEAC8F7C…F451156`。

## 验证

- 移植层可复现：用 `port/` 在新拆的 v1.19 树上重放（overlay → 42 个补丁 → 汉化器），
  再与构建用的工作树逐字节对比，除 `flutter/pubspec.lock` 外全等。
- 编辑器：`dart analyze` 无 issue；`flutter build windows --release` 通过。
- 引擎：`swift build -c release --product FotufilmHost` 通过（加入 Vogel 的文件不编译）。
- 汉化检查：`check-zh.cjs` 报 0 个被翻译的键、0 个缺失的滑块分组；本次新增 154 条词条。
- 运行（release 与 -debug 各一次，驱动脚本打开 5207-2.ARW、Gold 200 / Normal、EV 0/0.4）：
  三张快照正常生成，日志为 `reading: 2`、tabs (film, light, print, roll)；
  release 版不产生诊断日志（诊断代码确实被剔除）。
- 诊断版日志含新字段：`fotufilm diag reading: … holder=none frameLight=… crop=…`，
  以及 `fotufilm diag library: gen=3 rows=21 drawn=20 dropped=0 fresh=20 ms=306`。

## 系统要求

- Windows 10 1903+ / Windows 11，x64。
- 不支持视频；只出静态图像。
