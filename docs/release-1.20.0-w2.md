# Fotufilm for Windows 1.20.0-w2

1.20.0-w2 是 1.20.0-w1 的维护修订，只修 Windows 印相边框合成器的片边字坐标。
上游仍是 **v1.20**（2026-12-14，`87607bf7`）；功能范围、系统要求与 1.20.0-w1 相同。

## 修了什么

Windows 的印相边框由 `WindowsFrameCompositor` 重写，漏了 Mac `PrintFrameRenderer` 里两个
只会在特定布局下暴露的坐标步骤：

- **竖幅照片的胶片边框片边字消失**（`placement.rotated`）：`drawEdgePrinting` 的 2×2 逆矩阵把两条
  次对角线写反了。横向时 `du.y = dv.x = 0`，旧式恰好等价；竖幅时 `(u, v)` 落到 [0,1] 之外，
  片边字覆盖率为 0，`KODAK …` 与画幅编号全部不见（齿孔、照片与 DX 条码正常）。
- **120 / 16mm / Super 35 的片边字与 DX 条码**（`horizontalTransport == false`）：`drawEdgePrinting` /
  `drawEdgeBars` 没有按参考母带方向做 `translate(widthMM,0); rotate(π/2)`，也就是
  `(x,y) → (widthMM−y, x)`。120 的 KODAK 200 画到顶边，16mm 的 FN73 直接被画到画布外。
- 顺带修了 `photoRect()` 的 rotated 分支（只在旋转布局下的相纸/纸夹遮光与涂饰用得到）。

代码改动只有 `port/overlay/Sources/FotufilmHost/HostFrames+Windows.swift` 一个文件；`work/1.20` 同步。

## 验证（1.20.0-w2 release exe，fresh 用户目录，driver）

- 竖幅 3264×4514 JPEG + Gold 200 + 35mm：左侧竖排 `KODAK GB 200-7` 与 `1` / `1A` 出现。
- 竖幅 + Portra 400：片边字与右侧 DX 条码同时出现。
- 120 + Gold 200：`KODAK 200` 沿左侧竖排（不再在顶边）；16mm + Eterna 500：`FN73` 回到片边。
- 横向 35mm 基线：除标题栏日期 71 个像素外与 1.20.0-w1 的截图逐像素相同；compare 前后逐像素相同。
- 竖幅 0.5 倍 JPEG 导出（2195×2383）带片边字；单文件 exe `--extract-only` 378 文件含
  `complete.flag`，`--runtime-dir` 竖幅截图与 dist/app 的 w2 截图同哈希。

## 构建

- 上游 **v1.20**（`87607bf7`），移植版本号 `1.20.0-w2`。
- AOT 复用 `aot-windows-119`：52 个 Vulkan 变体 + CPU 回退核（`Sources/FotofilmHalide` 未改）。
- 单文件便携版：`Fotufilm-1.20.0-w2-win64.exe`，112,045,948 B，SHA-256
  `40A8976928E7C91F34036C1CBEB722701455358E8A1648585B2D2850C42BA57D`。
  本 Release 只发布这一份正式版 exe；`-debug` 诊断版只在本地用于排查，不随 Release 发布。

## 系统要求

- Windows 10 1903+ / Windows 11，x64。
- 支持 AVX2 的 CPU；没有支持 Vulkan 的显卡时自动用 CPU 回退核出图。
- 只支持静态图像，不支持视频。
